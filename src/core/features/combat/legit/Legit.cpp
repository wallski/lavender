#include "pch.h"
#include "Legit.h"
#include "../CombatShared.h"
#include "../../../systems/view/View.h"
#include "../WeaponState.h"
#include "../Penetration.h"
#include "../Accuracy.h"
#include "../../../../render/Renderer.h"
#include "../../../hooks/CreateMoveHook.h"
#include "../../../../config/OffsetConfig.h"
#include "triggerbot/UsercmdLayout.h"
#include "../../../systems/Tracing.h"
#include "../../../systems/schemas/Schemas.h"
#include "../../../systems/cstypes.hpp"
#include "../../../memory/Proto.h"
#include "../../../math/math.hpp"
#include "../../../math/hash.hpp"
#include "../../../diagnostics/Log.h"
#include "imgui.h"
#include <atomic>
#include <cmath>

namespace Legit {

    static std::atomic<bool> g_enabled{ true };
    static GroupSettings g_groups[Count];

    static constexpr const char* kGroupNames[Count] = {
        "Pistol", "SMG", "Rifle", "Shotgun", "Sniper", "LMG"
    };

    // ---- bind state (updated on the render thread only) ----
    static bool g_aimToggle[Count]{};
    static bool g_aimLast[Count]{};
    static bool g_trigToggle[Count]{};
    static bool g_trigLast[Count]{};

    // Published to the CreateMove callback.
    static std::atomic<int>  g_activeGroup{ -1 };
    static std::atomic<int>  g_lastGroup{ 2 };
    static std::atomic<bool> g_aimActive{ false };
    static std::atomic<bool> g_trigActive{ false };
    static std::atomic<bool> g_trigTarget{ false };
    static std::atomic<uint64_t> g_trigSince{ 0 };
    static std::atomic<uintptr_t> g_trigPawn{ 0 };
    static std::atomic<int>  g_trigHitgroup{ 0 };

    // Silent aim: world angle the last accepted target point produced. Written by
    // the scan, consumed by the fire write in the same CreateMove call.
    static Vec3 g_trigAngle{};
    static bool g_trigAngleValid = false;

    static std::atomic<uint32_t> g_rng{ 0x41C64E6Du };

    // aim smoothing
    static ULONGLONG g_lastTickMs = 0;
    static float g_mpU = 0.0f;
    static float g_mpV = 0.0f;
    static ULONGLONG g_mpNextRoll = 0;
    static constexpr ULONGLONG kMultiPointRerollMs = 350;

    static constexpr float kHeadRadius = 3.2f;
    static constexpr float kNeckRadius = 2.5f;
    static constexpr float kChestRadius = 8.0f;
    static constexpr float kStomachRadius = 7.0f;
    static constexpr float kPelvisRadius = 7.0f;

    template <typename T>
    static T SafeRead(uintptr_t address, T fallback = T{}) {
        if (address < 0x10000) return fallback;
        __try { return *reinterpret_cast<T*>(address); }
        __except (EXCEPTION_EXECUTE_HANDLER) { return fallback; }
    }

    static float Rand01() {
        uint32_t x = g_rng.load(std::memory_order_relaxed);
        x ^= x << 13; x ^= x >> 17; x ^= x << 5;
        g_rng.store(x, std::memory_order_relaxed);
        return static_cast<float>(x & 0xFFFFFFu) / static_cast<float>(0x1000000u);
    }

    static bool IsGameFocused() {
        HWND fg = GetForegroundWindow();
        if (!fg) return false;
        DWORD pid = 0;
        GetWindowThreadProcessId(fg, &pid);
        return pid == GetCurrentProcessId();
    }

    static void GetScreenSize(float& w, float& h) {
        w = 0.0f;
        h = 0.0f;
        HWND hwnd = GetForegroundWindow();
        if (!hwnd) return;
        RECT rect{};
        if (!GetClientRect(hwnd, &rect)) return;
        w = static_cast<float>(rect.right - rect.left);
        h = static_cast<float>(rect.bottom - rect.top);
    }

    static bool ReadViewAngles(Vec3& out) {
        if (!OffsetConfig::globals.dwViewAngles) return false;
        __try { out = *reinterpret_cast<Vec3*>(OffsetConfig::globals.dwViewAngles); }
        __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
        return std::isfinite(out.x) && std::isfinite(out.y);
    }

    static void WriteViewAngles(const Vec3& angles) {
        if (!OffsetConfig::globals.dwViewAngles) return;
        __try { *reinterpret_cast<Vec3*>(OffsetConfig::globals.dwViewAngles) = angles; }
        __except (EXCEPTION_EXECUTE_HANDLER) {}
    }

    static bool BindActive(bool& toggle, bool& last, int key, int mode) {
        if (key == 0 || mode == BindAlways) return true;
        const bool down = (GetAsyncKeyState(key) & 0x8000) != 0;
        if (mode == BindToggle) {
            if (down && !last) toggle = !toggle;
            last = down;
            return toggle;
        }
        last = down;
        return down;
    }

    static bool IsClearToBone(uintptr_t localPawn, uintptr_t targetPawn, const Vec3& bonePos, const Vec3& eye) {
        const math::vector3 from{ eye.x, eye.y, eye.z };
        const math::vector3 to{ bonePos.x, bonePos.y, bonePos.z };
        // Use the same visibility path the working bots use (Tracing::IsVisible)
        // instead of a raw Trace + fraction test.
        return Tracing::IsVisible(from, to, targetPawn, localPawn);
    }

    static bool IsMaxAccuracy(uintptr_t pawn, const WeaponState::Data& weapon) {
        const int flags = SafeRead<int>(pawn + SCHEMA("C_BaseEntity", "m_fFlags"_hash));
        const auto velOff = OffsetConfig::fields.m_vecAbsVelocity;
        if (!velOff) return (flags & 1) == 0;
        const auto velocity = SafeRead<math::vector3>(pawn + velOff);
        if ((flags & 1) == 0) return true;
        return velocity.length_2d() <= weapon.maxSpeed * 0.34f;
    }

    static math::vector3 ToMath(const Vec3& v) { return math::vector3{ v.x, v.y, v.z }; }

    // ---------------------------------------------------------------------
    //  Aim
    // ---------------------------------------------------------------------
    static void RunAim(const GroupSettings& cfg, uintptr_t localPawn, int localTeam,
        const WeaponState::Data& weapon, float dt)
    {
        Vec3 localEye{};
        if (!CombatShared::GetEyePosition(localPawn, localEye)) return;

        Vec3 currentAngles{};
        if (!ReadViewAngles(currentAngles)) return;

        const auto& enemies = CombatShared::EnemiesFrame();
        if (enemies.empty()) return;

        const uint32_t mask = static_cast<uint32_t>(cfg.hitboxMask);
        const float maxFov = cfg.fov;

        math::vector3 right{};
        math::vector3 up{};
        math::vector3 angles{ currentAngles.x, currentAngles.y, 0.0f };
        angles.to_directions(nullptr, &right, &up);

        float mpU = 0.0f;
        float mpV = 0.0f;
        if (cfg.multipoint && cfg.multipointScale > 0.0f) {
            const ULONGLONG nowMs = GetTickCount64();
            const float scale = std::clamp(cfg.multipointScale * 0.01f, 0.0f, 1.0f);
            if (g_mpNextRoll == 0 || nowMs >= g_mpNextRoll) {
                const float theta = Rand01() * 6.2831853f;
                const float radius = std::sqrt(Rand01()) * scale;
                g_mpU = std::cos(theta) * radius;
                g_mpV = std::sin(theta) * radius;
                g_mpNextRoll = nowMs + kMultiPointRerollMs;
            }
            mpU = g_mpU;
            mpV = g_mpV;
        }

        Vec3 chosenPoint{};
        bool haveTarget = false;
        float bestScore = 0.0f;

        for (const auto& e : enemies) {
            if (e.health <= 0 || !e.pawn) continue;
            if (cfg.teamCheck && e.team == localTeam) continue;

            const struct { uint32_t bit; const Vec3* pos; float radius; int hitgroup; } parts[] = {
                { HbHead,    &e.headPos,    kHeadRadius,    1 },
                { HbNeck,    &e.neckPos,    kNeckRadius,    8 },
                { HbChest,   &e.chestPos,   kChestRadius,   2 },
                { HbStomach, &e.stomachPos, kStomachRadius, 3 },
                { HbPelvis,  &e.pelvisPos,  kPelvisRadius,  4 },
            };

            bool havePoint = false;
            float pointFov = 0.0f;
            Vec3 point{};

            for (const auto& part : parts) {
                if ((mask & part.bit) == 0) continue;

                const Vec3& center = *part.pos;
                if (center.Length() < 1.0f) continue;

                float us[4]{};
                float vs[4]{};
                int count = 0;

                if (mpU != 0.0f || mpV != 0.0f) { us[count] = mpU; vs[count] = mpV; count++; }
                us[count] = 0.0f; vs[count] = 0.0f; count++;

                if (cfg.multipoint && cfg.multipointScale > 0.0f) {
                    const float scale = std::clamp(cfg.multipointScale * 0.01f, 0.0f, 1.0f);
                    for (int i = 0; i < 2; ++i) {
                        const float theta = Rand01() * 6.2831853f;
                        const float radius = std::sqrt(Rand01()) * scale;
                        us[count] = std::cos(theta) * radius;
                        vs[count] = std::sin(theta) * radius;
                        count++;
                    }
                }

                for (int i = 0; i < count; ++i) {
                    const Vec3 candidate{
                        center.x + (right.x * us[i] + up.x * vs[i]) * part.radius,
                        center.y + (right.y * us[i] + up.y * vs[i]) * part.radius,
                        center.z + (right.z * us[i] + up.z * vs[i]) * part.radius
                    };

                    const Vec3 aimAngles = CombatShared::CalculateAngle(localEye, candidate);
                    const float fov = CombatShared::AngleDistance(currentAngles, aimAngles);
                    if (fov > maxFov) continue;

                    // "Visible only" toggle: when on, a target must be clear of geometry to be
// considered. When off, walls are ignored entirely - no trace and no
                    // penetration/damage requirement.
                    if (cfg.visibleOnly) {
                        if (!IsClearToBone(localPawn, e.pawn, candidate, localEye)) continue;
                    }

                    point = candidate;
                    pointFov = fov;
                    havePoint = true;
                    break;
                }

                if (havePoint) break;
            }

            if (!havePoint) continue;

            float score;
            switch (cfg.priority) {
            case PriorityLowestHp: score = static_cast<float>(e.health); break;
            case PriorityDistance: score = (point - localEye).Length(); break;
            default:               score = pointFov; break;
            }

            if (!haveTarget || score < bestScore) {
                haveTarget = true;
                bestScore = score;
                chosenPoint = point;
            }
        }

        if (!haveTarget) return;

        const Vec3 targetAngles = CombatShared::CalculateAngle(localEye, chosenPoint);

        Vec3 delta = targetAngles - currentAngles;
        while (delta.y > 180.0f) delta.y -= 360.0f;
        while (delta.y < -180.0f) delta.y += 360.0f;

        Vec3 finalAngles = targetAngles;
        if (cfg.smooth > 1) {
            const float per60 = 1.0f / static_cast<float>(cfg.smooth);
            const float factor = 1.0f - std::pow(1.0f - per60, dt * 60.0f);
            finalAngles.x = currentAngles.x + delta.x * factor;
            finalAngles.y = currentAngles.y + delta.y * factor;
            finalAngles.z = 0.0f;

            if (cfg.humanize && (std::fabs(delta.x) > 0.01f || std::fabs(delta.y) > 0.01f)) {
                finalAngles.x += (Rand01() - 0.5f) * cfg.humanizeAmount;
                finalAngles.y += (Rand01() - 0.5f) * cfg.humanizeAmount;
            }
            CombatShared::NormalizeAngles(finalAngles);
        }

        if (!std::isfinite(finalAngles.x) || !std::isfinite(finalAngles.y)) return;
        WriteViewAngles(finalAngles);
        (void)weapon;
    }

    // ---------------------------------------------------------------------
    //  Trigger target scan (render thread)
    // ---------------------------------------------------------------------
    static void RunTriggerScan(const GroupSettings& cfg, uintptr_t localPawn, int localTeam,
        const WeaponState::Data& weapon, const Vec3& eye, float inaccuracy)
    {
        g_trigTarget.store(false, std::memory_order_relaxed);
        g_trigAngleValid = false;
        if (!localPawn) return;

        // Silent aim selects by angle from the real view, not by screen distance:
        // the target may be far outside the crosshair pixel radius.
        Vec3 view{};
        const bool silentScan = cfg.silentAim && ReadViewAngles(view);
        if (cfg.silentAim && !silentScan) return;

        float sw = 0.0f, sh = 0.0f;
        GetScreenSize(sw, sh);
        if (sw <= 1.0f || sh <= 1.0f) return;

        const float cx = sw * 0.5f;
        const float cy = sh * 0.5f;

        constexpr float rHead = 8.0f;
        constexpr float rBody = 13.0f;
        const uint32_t mask = static_cast<uint32_t>(cfg.hitboxMask);

        const auto& enemies = CombatShared::EnemiesFrame();

        for (const auto& e : enemies) {
            if (e.health <= 0 || !e.pawn) continue;
            if (cfg.teamCheck && e.team == localTeam) continue;

            struct Cand { const Vec3* pos; int hitgroup; float radius; };
            const Cand candidates[] = {
                { &e.headPos,    1, rHead },
                { &e.neckPos,    8, rHead },
                { &e.chestPos,   2, rBody },
                { &e.stomachPos, 3, rBody },
                { &e.pelvisPos,  4, rBody },
            };

            for (const auto& c : candidates) {
                if (cfg.triggerHeadOnly && c.hitgroup != 1) continue;
                if (!cfg.triggerHeadOnly) {
                    switch (c.hitgroup) {
                    case 1: if ((mask & HbHead) == 0) continue; break;
                    case 8: if ((mask & HbNeck) == 0) continue; break;
                    case 2: if ((mask & HbChest) == 0) continue; break;
                    case 3: if ((mask & HbStomach) == 0) continue; break;
                    default: if ((mask & HbPelvis) == 0) continue; break;
                    }
                }

                const Vec3& bone = *c.pos;
                if (bone.Length() < 1.0f) continue;

                if (silentScan) {
                    const auto aimAngles = CombatShared::CalculateAngle(eye, bone);
                    if (CombatShared::AngleDistance(view, aimAngles) > cfg.silentFov) continue;
                }
                else {
                    Vec3 screen{};
                    if (!CombatShared::WorldToScreen(bone, screen)) continue;
                    const float dx = screen.x - cx;
                    const float dy = screen.y - cy;
                    if ((dx * dx + dy * dy) >= c.radius * c.radius) continue;
                }

                const auto point = ToMath(bone);
                const float distance = (point - ToMath(eye)).length();
                if (distance < 1.0f) continue;

                float damage;
                bool passes;

                if (cfg.autowall) {
                    const auto pen = Penetration::Run(ToMath(eye), point, weapon, e.pawn,
                        localPawn, localTeam, c.hitgroup);
                    passes = pen.valid && pen.damage >= static_cast<float>(cfg.minDamage);
                    damage = pen.damage;
                }
                else {
                    if (!IsClearToBone(localPawn, e.pawn, bone, eye)) continue;
                    damage = Penetration::MaxDamage(weapon, c.hitgroup, e.armor, e.hasHelmet, e.team);
                    passes = damage >= static_cast<float>(cfg.minDamage);
                }

                if (!passes) continue;

                if (cfg.triggerHitchance > 0 && !IsMaxAccuracy(localPawn, weapon)) {
                    const float hc = Accuracy::Hitchance(inaccuracy, weapon.spread, distance, 3.5f);
                    if (hc * 100.0f < static_cast<float>(cfg.triggerHitchance)) continue;
                }

                // Start the reaction timer ONCE per target. The old condition also tested
                // g_trigTarget, which is cleared at the top of every scan, so the
                // timestamp was rewritten on every tick and the delay never elapsed
                // (the trigger only fired on ticks that happened to run between two
                // scans - i.e. "once in a blue moon").
                if (g_trigPawn.load(std::memory_order_relaxed) != e.pawn) {
                    g_trigPawn.store(e.pawn, std::memory_order_relaxed);
                    g_trigSince.store(GetTickCount64(), std::memory_order_relaxed);
                }

                g_trigHitgroup.store(c.hitgroup, std::memory_order_relaxed);
                g_trigAngle = CombatShared::CalculateAngle(eye, bone);
                g_trigAngleValid = true;
                g_trigTarget.store(true, std::memory_order_relaxed);
                return;
            }
        }
    }

    // ---------------------------------------------------------------------
    //  Render-thread tick
    // ---------------------------------------------------------------------
    void Tick() {
        const ULONGLONG nowMs = GetTickCount64();
        float dt = 1.0f / 60.0f;
        if (g_lastTickMs != 0) dt = static_cast<float>(nowMs - g_lastTickMs) / 1000.0f;
        g_lastTickMs = nowMs;
        if (dt <= 0.0f || dt > 0.1f) dt = 1.0f / 60.0f;

        const bool reset = !g_enabled.load(std::memory_order_relaxed)
            || Renderer::IsMenuOpen() || !IsGameFocused();

        const auto pawn = reset ? 0 : CombatShared::GetLocalPawn();
        const auto weapon = pawn ? WeaponState::Get() : WeaponState::Data{};
        const int group = (pawn && weapon.valid) ? GroupForWeaponType(weapon.type) : -1;
        if (group >= 0) g_lastGroup.store(group, std::memory_order_relaxed);

        if (reset || group < 0) {
            g_activeGroup.store(-1, std::memory_order_relaxed);
            g_aimActive.store(false, std::memory_order_relaxed);
            g_trigActive.store(false, std::memory_order_relaxed);
            g_trigTarget.store(false, std::memory_order_relaxed);
            g_trigPawn.store(0, std::memory_order_relaxed);
            g_trigSince.store(0, std::memory_order_relaxed);
            return;
        }

        auto& cfg = g_groups[group];

        const bool aimActive = cfg.aimbot
            && BindActive(g_aimToggle[group], g_aimLast[group], cfg.aimbotKey, cfg.aimbotMode);
        const bool trigActive = cfg.triggerbot
            && BindActive(g_trigToggle[group], g_trigLast[group], cfg.triggerKey, cfg.triggerMode);

        g_activeGroup.store(group, std::memory_order_relaxed);
        g_aimActive.store(aimActive, std::memory_order_relaxed);
        g_trigActive.store(trigActive, std::memory_order_relaxed);

        const int localTeam = SafeRead<int>(pawn + OffsetConfig::fields.m_iTeamNum);

        // Silent aim takes precedence: when it is on the camera never locks, and the
        // shot is redirected inside CreateMove instead.
        if (aimActive && !cfg.silentAim) RunAim(cfg, pawn, localTeam, weapon, dt);

        // The trigger scan itself runs in OnCreateMove (game thread). It has to:
        // Penetration::Run reuses one static trace buffer that the overlay and
        // rage also use on this thread, so scanning from the render thread raced
        // them and produced "randomly refuses to shoot". Tick() only manages the
        // enable state here.
        if (!trigActive && !cfg.silentAim) {
            g_trigTarget.store(false, std::memory_order_relaxed);
            g_trigPawn.store(0, std::memory_order_relaxed);
            g_trigSince.store(0, std::memory_order_relaxed);
        }
    }

    // ---------------------------------------------------------------------
    //  CreateMove: trigger fire + seed
    // ---------------------------------------------------------------------
    static void OnCreateMove(void* cmdPtr) {
        if (!g_enabled.load(std::memory_order_relaxed)) return;
        if (Renderer::IsMenuOpen()) return;

        auto* cmd = static_cast<UsercmdLayout*>(cmdPtr);
        if (!cmd) return;

        const int group = g_activeGroup.load(std::memory_order_relaxed);
        if (group < 0 || group >= Count) return;

        const auto pawn = CombatShared::GetLocalPawn();
        const auto controller = CombatShared::GetLocalController();
        if (!pawn || !controller) return;

        const auto weapon = WeaponState::Get();
        if (!weapon.valid) return;

        auto& cfg = g_groups[group];

        const bool aimActive = g_aimActive.load(std::memory_order_relaxed);
        const bool trigActive = g_trigActive.load(std::memory_order_relaxed);

        // Silent aim is independent of the aimbot binding: it redirects whatever shot
        // the player takes. It only needs the triggerbot if the trigger is the thing
        // pulling the trigger.
        const bool aimSilent = cfg.silentAim;
        if (!trigActive && !aimSilent) {
            g_trigTarget.store(false, std::memory_order_relaxed);
            g_trigPawn.store(0, std::memory_order_relaxed);
            g_trigSince.store(0, std::memory_order_relaxed);
            return;
        }

        // Scan on the game thread, synchronously, right before the fire decision.
        g_trigTarget.store(false, std::memory_order_relaxed);
        {
            const int localTeam = SafeRead<int>(pawn + OffsetConfig::fields.m_iTeamNum);
            Vec3 eye{};
            if (CombatShared::GetEyePosition(pawn, eye)) {
                const float inaccuracy = Accuracy::GetInaccuracy(weapon.weapon);
                RunTriggerScan(cfg, pawn, localTeam, weapon, eye, inaccuracy);
            }
        }

        const bool haveTarget = g_trigTarget.load(std::memory_order_relaxed);
        const bool userFiring = (cmd->buttons.value & cstypes::command_buttons::in_attack) != 0;

        // The triggerbot waits out its reaction delay. Silent aim never adds a
        // delay of its own: it only redirects a shot that is already happening.
        bool triggerFire = false;
        if (trigActive && haveTarget) {
            const uint64_t since = g_trigSince.load(std::memory_order_relaxed);
            const uint64_t now = GetTickCount64();
            triggerFire = since == 0
                || (now >= since && (now - since) >= static_cast<uint64_t>(cfg.triggerDelay));
        }

        // Silent auto-shoot: the silent target is enough, no triggerbot and no
        // crosshair alignment needed. Same reaction delay as the trigger.
        bool autoFire = false;
        if (cfg.autoShoot && aimSilent && haveTarget) {
            const uint64_t since = g_trigSince.load(std::memory_order_relaxed);
            const uint64_t now = GetTickCount64();
            autoFire = since == 0
                || (now >= since && (now - since) >= static_cast<uint64_t>(cfg.triggerDelay));
        }

        const bool fireNow = triggerFire || autoFire;
        const bool silentRedirect = aimSilent && haveTarget && g_trigAngleValid;
        if (!fireNow && !(silentRedirect && userFiring)) return;

        const int tick = WeaponState::GetTickBase(controller);

        const auto baseRaw = reinterpret_cast<std::uintptr_t>(cmd->pb.base);
        auto* base = baseRaw >= 0x10000
            ? reinterpret_cast<proto::base_usercmd_pb*>(baseRaw + proto::message_impl_offset)
            : nullptr;

        auto* history = reinterpret_cast<proto::repeated_ptr_field<proto::input_history_entry>*>(&cmd->pb.input_history);
        const int historySize = (history && history->m_rep) ? history->m_current_size : 0;

        Vec3 view{};
        if (!ReadViewAngles(view)) return;
        const auto punch = Accuracy::GetAimPunch(pawn);

        math::vector3 historyAngles{ view.x - punch.x, view.y - punch.y, 0.0f };
        if (silentRedirect) {
            // Send the shot along the target angle while dwViewAngles keeps the
            // player's real camera, so nothing visibly snaps.
            historyAngles = math::vector3{ g_trigAngle.x - punch.x, g_trigAngle.y - punch.y, 0.0f };
        }
        bool seedCorrected = false;
        int seedTickOut = 0;

        if (cfg.seedMode && tick > 0) {
            // Same solver the ragebot uses: keep the bullet on the crosshair line
            // (1 unit of slack per 1k units) so spread cannot take the shot off the
            // hitbox we are already pointing at.
            const float inaccuracy = Accuracy::GetInaccuracy(weapon.weapon);
            const int seedBias = std::clamp(Accuracy::GetSeedTickBias(), -8, 2);
            const int shotTick = tick + seedBias;
            Vec3 eyeRaw{};
            if (inaccuracy > 0.0f && CombatShared::GetEyePosition(pawn, eyeRaw)) {
                const math::vector3 eye = ToMath(eyeRaw);
                math::vector3 fwd{};
                math::helpers::angle_vectors_left(historyAngles, &fwd, nullptr, nullptr);
                const math::vector3 point = eye + fwd * 1024.0f;

                const auto solve = Accuracy::SolveNoSpread(historyAngles, shotTick, inaccuracy,
                    weapon.spread, weapon.recoilIndex, weapon.itemDef, weapon.numBullets,
                    eye, point, 1.0f);

                if (solve.ok) {
                    historyAngles = solve.angle;
                    seedCorrected = true;
                    seedTickOut = shotTick;

                    // Silent: the corrected angle travels on the history entry only.
                    // Writing the command angles here is what made the seeded trigger
                    // yank the camera onto the target.
                    if (!silentRedirect) {
                        if (base) {
                            if (auto* angles = base->mutable_viewangles()) {
                                angles->set_x(solve.angle.x);
                                angles->set_y(solve.angle.y);
                            }
                        }
                        if (OffsetConfig::globals.dwViewAngles) {
                            __try { *reinterpret_cast<Vec3*>(OffsetConfig::globals.dwViewAngles) = Vec3{ solve.angle.x, solve.angle.y, view.z }; }
                            __except (EXCEPTION_EXECUTE_HANDLER) {}
                        }
                    }
                }
            }
        }

        for (int i = 0; i < historySize; ++i) {
            auto* entry = history->mutable_at(i);
            if (!entry) continue;

            if (auto* a = entry->mutable_view_angles()) {
                a->set_x(historyAngles.x);
                a->set_y(historyAngles.y);
                if (seedCorrected) a->set_z(historyAngles.z);
            }

            if (seedCorrected && seedTickOut > 0) {
                entry->set_player_tick_count(seedTickOut);
                entry->set_player_tick_fraction(0.0f);
            }

            if (entry->has_sv_interp0()) { auto* ip = entry->mutable_sv_interp0(); ip->set_src_tick(-1); ip->set_dst_tick(-1); ip->set_frac(0.0f); }
            if (entry->has_sv_interp1()) { auto* ip = entry->mutable_sv_interp1(); ip->set_src_tick(-1); ip->set_dst_tick(-1); ip->set_frac(0.0f); }
            if (entry->has_cl_interp())  { entry->mutable_cl_interp()->set_frac(0.0f); }
        }

        if (historySize > 0) {
            cmd->pb.has_bits.bits |= 0x20u;
            cmd->pb.attack1_start_history_index = historySize - 1;
        }

        // Test build: the command viewangles are what the client feeds back into
        // the local view, so writing them snapped the crosshair. The shot is
        // carried only on the input-history entry instead.

        cmd->buttons.value |= cstypes::command_buttons::in_attack;
        cmd->buttons.value_changed |= cstypes::command_buttons::in_attack;

        (void)seedCorrected;
    }

    // ---------------------------------------------------------------------
    //  Lifecycle / accessors
    // ---------------------------------------------------------------------
    bool Initialize() {
        CreateMoveHook::Register(&OnCreateMove);
        Log("[Lavender] Legit: registered\n");
        return true;
    }

    void Shutdown() {
        g_enabled.store(false);
        g_activeGroup.store(-1);
        g_trigTarget.store(false);
    }

    bool IsEnabled() { return g_enabled.load(); }
    void SetEnabled(bool enabled) { g_enabled.store(enabled); }

    GroupSettings* GetGroup(int group) {
        if (group < 0 || group >= Count) return nullptr;
        return &g_groups[group];
    }

    const char* GroupName(int group) {
        if (group < 0 || group >= Count) return "?";
        return kGroupNames[group];
    }

    int GroupForWeaponType(int type) {
        if (type >= 1 && type <= 6) return type - 1;
        return -1;
    }

    float GetActiveFov() {
        const int g = g_lastGroup.load(std::memory_order_relaxed);
        if (g < 0 || g >= Count) return 0.0f;
        const GroupSettings& cfg = g_groups[g];
        if (cfg.silentAim && cfg.silentFov > 0.0f) return cfg.silentFov;
        return cfg.fov;
    }
}
