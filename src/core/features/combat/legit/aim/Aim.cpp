#include "pch.h"
#include "Aim.h"
#include "../../CombatShared.h"
#include "../triggerbot/Triggerbot.h"
#include "../../../../../config/OffsetConfig.h"
#include "../../../../../render/Renderer.h"
#include "../../../../../core/systems/Tracing.h"
#include "../../../../../core/diagnostics/Log.h"
#include <cmath>
#include <atomic>

namespace Aim {

    static volatile LONG g_enabled = 0;
    static volatile LONG g_key = VK_XBUTTON1;
    static volatile LONG g_teamCheck = 1;
    static volatile LONG g_hitboxes = 0x01;
    static float g_fov = 5.0f;
    static volatile LONG g_smooth = 3;
    static volatile LONG g_multiPoint = 1;
    static float g_multiPointScale = 35.0f;
    static volatile LONG g_humanize = 1;
    static float g_humanizeAmount = 0.10f;
    static volatile LONG g_priority = Priority_Crosshair;

    // Time of the previous Tick() so the aim path can detect a fresh engagement.
    static ULONGLONG g_lastTickMs = 0;

    // One smooth, slightly curved path per engagement instead of per-frame noise.
    static bool      g_pathActive = false;
    static Vec3      g_pathFrom{};
    static Vec3      g_pathTo{};
    static Vec3      g_pathCtrl{};
    static ULONGLONG g_pathStartMs = 0;
    static float     g_pathDurationMs = 1.0f;
    static uintptr_t g_pathPawn = 0;
    static Vec3      g_pathPoint{};

    static constexpr uint32_t HB_HEAD = 1u << 0;
    static constexpr uint32_t HB_NECK = 1u << 1;
    static constexpr uint32_t HB_CHEST = 1u << 2;
    static constexpr uint32_t HB_STOMACH = 1u << 3;
    static constexpr uint32_t HB_PELVIS = 1u << 4;

    // Approximate hitbox capsule radii (world units) so multipoint offsets stay
    // inside the model instead of floating next to it.
    static constexpr float kHeadRadius = 3.2f;
    static constexpr float kNeckRadius = 2.5f;
    static constexpr float kChestRadius = 8.0f;
    static constexpr float kStomachRadius = 7.0f;
    static constexpr float kPelvisRadius = 7.0f;

    static constexpr ULONGLONG kMultiPointRerollMs = 350;

    struct Part {
        uint32_t mask;
        const Vec3* pos;
        float radius;
    };

    // Held multipoint offset, in camera right/up units (-1..1).
    static float g_mpU = 0.0f;
    static float g_mpV = 0.0f;
    static ULONGLONG g_mpNextRoll = 0;

    static std::atomic<uint32_t> g_rng{ 0x2545F491u };

    static float Rand01() {
        uint32_t x = g_rng.load(std::memory_order_relaxed);
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        g_rng.store(x, std::memory_order_relaxed);
        return (float)(x & 0xFFFFFFu) / (float)0x1000000u;
    }

    static bool IsGameFocused() {
        HWND fg = GetForegroundWindow();
        if (!fg) return false;
        DWORD pid = 0;
        GetWindowThreadProcessId(fg, &pid);
        return pid == GetCurrentProcessId();
    }

    static bool ReadViewAngles(Vec3& out) {
        if (!OffsetConfig::globals.dwViewAngles) return false;
        __try {
            out = *reinterpret_cast<Vec3*>(OffsetConfig::globals.dwViewAngles);
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
            return false;
        }
        return std::isfinite(out.x) && std::isfinite(out.y);
    }

    static void WriteViewAngles(const Vec3& angles) {
        if (!OffsetConfig::globals.dwViewAngles) return;
        __try {
            *reinterpret_cast<Vec3*>(OffsetConfig::globals.dwViewAngles) = angles;
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {}
    }

    static int ReadLocalTeam(uintptr_t pawn) {
        __try {
            return *reinterpret_cast<int*>(pawn + OffsetConfig::fields.m_iTeamNum);
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
            return 0;
        }
    }

    static bool IsClearToBone(uintptr_t localPawn, uintptr_t targetPawn, const Vec3& bonePos) {
        Vec3 eye;
        if (!CombatShared::GetEyePosition(localPawn, eye)) return false;

        const math::vector3 from{ eye.x, eye.y, eye.z };
        const math::vector3 to{ bonePos.x, bonePos.y, bonePos.z };

        auto filter = Tracing::MakeFilter(localPawn, 0x1c3003, 4);
        auto result = Tracing::Trace(from, to, filter);

        if (result.fraction >= 0.97f) {
            static ULONGLONG s_lastVis = 0;
            const ULONGLONG now = GetTickCount64();
            if (now - s_lastVis > 1000) {
                s_lastVis = now;
                Log("[aimvis] why=frac frac=%.3f hit=%d\n",
                    result.fraction, result.hitEntity == targetPawn ? 1 : 0);
            }
            return true;
        }
        if (result.hitEntity == targetPawn) {
            static ULONGLONG s_lastVis = 0;
            const ULONGLONG now = GetTickCount64();
            if (now - s_lastVis > 1000) {
                s_lastVis = now;
                Log("[aimvis] why=target frac=%.3f\n", result.fraction);
            }
            return true;
        }
        return false;
    }

    static void RollMultiPoint(float scale) {
        const float theta = Rand01() * 6.2831853f;
        const float radius = std::sqrt(Rand01()) * scale;
        g_mpU = std::cos(theta) * radius;
        g_mpV = std::sin(theta) * radius;
        g_mpNextRoll = GetTickCount64() + kMultiPointRerollMs;
    }

    static void StartAimPath(const Vec3& from, const Vec3& to, float bendDeg,
        float durationMs, uintptr_t pawn) {
        Vec3 delta = to - from;
        while (delta.y > 180.0f) delta.y -= 360.0f;
        while (delta.y < -180.0f) delta.y += 360.0f;

        g_pathFrom = from;
        g_pathTo = Vec3{ from.x + delta.x, from.y + delta.y, 0.0f };
        g_pathStartMs = GetTickCount64();
        g_pathDurationMs = durationMs > 1.0f ? durationMs : 1.0f;
        g_pathPawn = pawn;
        g_pathActive = true;

        const float length = std::sqrt(delta.x * delta.x + delta.y * delta.y);
        float sideX = 0.0f;
        float sideY = 0.0f;
        if (length > 0.0001f) {
            sideX = -delta.y / length;
            sideY = delta.x / length;
        }

        // Keep the bend proportional on tiny flicks so a 0.2 degree
        // correction doesn't swing wide.
        const float scale = length >= 5.0f ? 1.0f : length / 5.0f;
        const float sign = (Rand01() < 0.5f) ? -1.0f : 1.0f;
        const float bend = bendDeg * scale * sign * (0.35f + Rand01() * 0.65f);

        g_pathCtrl.x = from.x + delta.x * 0.5f + sideX * bend;
        g_pathCtrl.y = from.y + delta.y * 0.5f + sideY * bend;
    }

    static void EvaluateAimPath(float progress, Vec3& out) {
        if (progress < 0.0f) progress = 0.0f;
        if (progress > 1.0f) progress = 1.0f;

        const float remain = 1.0f - progress;
        const float t = 1.0f - remain * remain * remain;
        const float u = 1.0f - t;

        out.x = u * u * g_pathFrom.x + 2.0f * u * t * g_pathCtrl.x + t * t * g_pathTo.x;
        out.y = u * u * g_pathFrom.y + 2.0f * u * t * g_pathCtrl.y + t * t * g_pathTo.y;
        out.z = 0.0f;
    }

    void Tick() {
        if (g_enabled == 0) return;

        // Frame time since the previous Tick() decides whether this is a fresh
        // engagement (and so a fresh aim path).
        const ULONGLONG nowMs = GetTickCount64();
        float rawDt = 1.0f / 60.0f;
        if (g_lastTickMs != 0) rawDt = (float)(nowMs - g_lastTickMs) / 1000.0f;
        g_lastTickMs = nowMs;

        if (Renderer::IsMenuOpen() || !IsGameFocused() ||
            (GetAsyncKeyState(g_key) & 0x8000) == 0) {
            g_pathActive = false;
            return;
        }

        uintptr_t localPawn = CombatShared::GetLocalPawn();
        if (!localPawn) {
            g_pathActive = false;
            return;
        }

        Vec3 localEye;
        if (!CombatShared::GetEyePosition(localPawn, localEye)) {
            g_pathActive = false;
            return;
        }

        Vec3 currentAngles;
        if (!ReadViewAngles(currentAngles)) {
            g_pathActive = false;
            return;
        }

        const auto& enemies = CombatShared::EnemiesFrame();
        if (enemies.empty()) {
            g_pathActive = false;
            return;
        }

        const uint32_t mask = (uint32_t)g_hitboxes;
        const float maxFov = g_fov;
        const bool teamCheck = (g_teamCheck != 0);
        const int localTeam = ReadLocalTeam(localPawn);
        const int priority = g_priority;

        const bool allowWall = Triggerbot::IsEnabled() && Triggerbot::IsAutowall();
        const float minDamage = (float)Triggerbot::GetMinDamage();
        WeaponData::Entry weapon;
        const bool hasWeapon = allowWall && WeaponData::ReadActive(weapon) &&
            WeaponData::IsGun(weapon);

        const bool multiPoint = (g_multiPoint != 0);
        float scale = g_multiPointScale * 0.01f;
        if (scale < 0.0f) scale = 0.0f;
        if (scale > 1.0f) scale = 1.0f;

        math::vector3 right{};
        math::vector3 up{};
        math::vector3 angles{ currentAngles.x, currentAngles.y, 0.0f };
        angles.to_directions(nullptr, &right, &up);

        // One multipoint sample is held for a short while so the aim point
        // doesn't jitter every frame.
        float mpU = 0.0f;
        float mpV = 0.0f;
        if (multiPoint && scale > 0.0f) {
            if (g_mpNextRoll == 0 || nowMs >= g_mpNextRoll) {
                RollMultiPoint(scale);
            }
            mpU = g_mpU;
            mpV = g_mpV;
        }

        Vec3 chosenPoint{};
        uintptr_t chosenPawn = 0;
        bool haveTarget = false;
        float bestScore = 0.0f;

        for (const auto& e : enemies) {
            if (e.health <= 0) continue;
            if (!e.pawn) continue;
            if (teamCheck && e.team == localTeam) continue;

            const Part parts[] = {
                { HB_HEAD,    &e.headPos,    kHeadRadius },
                { HB_NECK,    &e.neckPos,    kNeckRadius },
                { HB_CHEST,   &e.chestPos,   kChestRadius },
                { HB_STOMACH, &e.stomachPos, kStomachRadius },
                { HB_PELVIS,  &e.pelvisPos,  kPelvisRadius },
            };

            // First visible point on this enemy, in the preference order
            // below, plus the angular distance of that point.
            bool  havePoint = false;
            float pointFov = 0.0f;
            Vec3  point{};

            for (const auto& part : parts) {
                if ((mask & part.mask) == 0) continue;

                const Vec3& center = *part.pos;
                if (center.Length() < 1.0f) continue;

                // Held offset first, then dead center, then two random
                // fallbacks so a blocked offset never loses the target.
                float us[4]{};
                float vs[4]{};
                int count = 0;

                if (mpU != 0.0f || mpV != 0.0f) {
                    us[count] = mpU;
                    vs[count] = mpV;
                    count++;
                }

                us[count] = 0.0f;
                vs[count] = 0.0f;
                count++;

                if (multiPoint && scale > 0.0f) {
                    for (int i = 0; i < 2; i++) {
                        const float theta = Rand01() * 6.2831853f;
                        const float radius = std::sqrt(Rand01()) * scale;
                        us[count] = std::cos(theta) * radius;
                        vs[count] = std::sin(theta) * radius;
                        count++;
                    }
                }

                for (int i = 0; i < count; i++) {
                    const Vec3 candidate{
                        center.x + (right.x * us[i] + up.x * vs[i]) * part.radius,
                        center.y + (right.y * us[i] + up.y * vs[i]) * part.radius,
                        center.z + (right.z * us[i] + up.z * vs[i]) * part.radius
                    };

                    const Vec3 aimAngles = CombatShared::CalculateAngle(localEye, candidate);
                    const float fov = CombatShared::AngleDistance(currentAngles, aimAngles);
                    if (fov > maxFov) continue;

                    // Visibility is checked before we ever move the view, so
                    // the crosshair is never pulled at a bone behind a wall.
                    if (!IsClearToBone(localPawn, e.pawn, candidate)) continue;

                    point = candidate;
                    pointFov = fov;
                    havePoint = true;
                    break;
                }

                if (havePoint) break;
            }

            if (!havePoint && hasWeapon) {
                for (const auto& part : parts) {
                    if ((mask & part.mask) == 0) continue;
                    const Vec3& center = *part.pos;
                    if (center.Length() < 1.0f) continue;

                    const Vec3 aimAngles = CombatShared::CalculateAngle(localEye, center);
                    const float fov = CombatShared::AngleDistance(currentAngles, aimAngles);
                    if (fov > maxFov) continue;

                    const float damageScale = (part.mask == HB_HEAD)
                        ? (weapon.headshotMultiplier > 0.0f ? weapon.headshotMultiplier : 4.0f)
                        : 1.0f;
                    const float wallDamage = Triggerbot::AutowallDamage(
                        localEye, center, localPawn, localTeam, weapon) * damageScale;
                    if (wallDamage < minDamage) continue;

                    static ULONGLONG s_lastWall = 0;
                    const ULONGLONG nowWall = GetTickCount64();
                    if (nowWall - s_lastWall > 1000) {
                        s_lastWall = nowWall;
                        Log("[aimwall] part=%u dmg=%.1f scale=%.2f min=%.0f\n",
                            part.mask, wallDamage, damageScale, minDamage);
                    }

                    point = center;
                    pointFov = fov;
                    havePoint = true;
                    break;
                }
            }

            if (!havePoint) continue;

            float score;
            switch (priority) {
            case Priority_LowestHp:
                score = (float)e.health;
                break;
            case Priority_Distance:
                score = (point - localEye).Length();
                break;
            default:
                score = pointFov;
                break;
            }

            if (!haveTarget || score < bestScore) {
                haveTarget = true;
                bestScore = score;
                chosenPoint = point;
                chosenPawn = e.pawn;
            }
        }

        if (!haveTarget) {
            g_pathActive = false;
            return;
        }

        const Vec3 targetAngles = CombatShared::CalculateAngle(localEye, chosenPoint);

        Vec3 delta = targetAngles - currentAngles;
        while (delta.y > 180.0f) delta.y -= 360.0f;
        while (delta.y < -180.0f) delta.y += 360.0f;

        const int smooth = g_smooth;
        const float bendDeg = (g_humanize != 0) ? g_humanizeAmount * 8.0f : 0.0f;
        const float distance = std::sqrt(delta.x * delta.x + delta.y * delta.y);

        // Smooth sets how long the curve takes; longer flicks get a bit more
        // travel time so the motion never looks like a snap.
        float durationMs = 30.0f + (float)smooth * 22.0f;
        durationMs *= 0.7f + distance * 0.015f;
        if (durationMs < 25.0f)   durationMs = 25.0f;
        if (durationMs > 1000.0f) durationMs = 1000.0f;

        float progress = 1.0f;
        if (g_pathActive && g_pathDurationMs > 0.0f) {
            progress = (float)(nowMs - g_pathStartMs) / g_pathDurationMs;
        }

        // A bone swap or multipoint reroll moves the endpoint a few units;
        // while locked that would snap the view, so give it a short curve.
        const bool pointMoved = (chosenPoint - g_pathPoint).Length() > 6.0f;
        const bool locked = g_pathActive && g_pathPawn == chosenPawn && progress >= 0.999f;

        const bool restart = !g_pathActive
            || g_pathPawn != chosenPawn
            || rawDt > 0.20f
            || (locked && pointMoved);

        if (restart) {
            float pathMs = durationMs;
            if (locked) {
                pathMs = 40.0f + (float)smooth * 8.0f;
                if (pathMs < 30.0f)  pathMs = 30.0f;
                if (pathMs > 160.0f) pathMs = 160.0f;
            }
            StartAimPath(currentAngles, targetAngles, bendDeg, pathMs, chosenPawn);
        }
        else {
            // Track the live target without restarting the curve: the endpoint
            // follows the hitbox, the start and bend stay fixed.
            Vec3 fresh = targetAngles - g_pathFrom;
            while (fresh.y > 180.0f) fresh.y -= 360.0f;
            while (fresh.y < -180.0f) fresh.y += 360.0f;
            g_pathTo = Vec3{ g_pathFrom.x + fresh.x, g_pathFrom.y + fresh.y, 0.0f };
        }

        g_pathPoint = chosenPoint;

        const float eased = (float)(nowMs - g_pathStartMs) / g_pathDurationMs;
        Vec3 finalAngles{};
        EvaluateAimPath(eased, finalAngles);
        CombatShared::NormalizeAngles(finalAngles);

        if (!std::isfinite(finalAngles.x) || !std::isfinite(finalAngles.y)) return;
        WriteViewAngles(finalAngles);
    }

    bool IsEnabled() { return g_enabled != 0; }
    void SetEnabled(bool enabled) { InterlockedExchange(&g_enabled, enabled ? 1 : 0); }

    int GetKey() { return g_key; }
    void SetKey(int key) { InterlockedExchange(&g_key, key); }

    bool IsTeamCheck() { return g_teamCheck != 0; }
    void SetTeamCheck(bool enabled) { InterlockedExchange(&g_teamCheck, enabled ? 1 : 0); }

    float GetFov() { return g_fov; }
    void SetFov(float fov) {
        if (fov < 0.1f) fov = 0.1f;
        if (fov > 180.0f) fov = 180.0f;
        g_fov = fov;
    }

    int GetSmooth() { return g_smooth; }
    void SetSmooth(int smooth) {
        if (smooth < 1) smooth = 1;
        if (smooth > 60) smooth = 60;
        InterlockedExchange(&g_smooth, smooth);
    }

    uint32_t GetHitboxes() { return (uint32_t)g_hitboxes; }
    void SetHitboxes(uint32_t mask) {
        if (mask == 0) mask = HB_HEAD;
        InterlockedExchange(&g_hitboxes, (LONG)mask);
    }

    bool IsMultiPoint() { return g_multiPoint != 0; }
    void SetMultiPoint(bool enabled) { InterlockedExchange(&g_multiPoint, enabled ? 1 : 0); }

    float GetMultiPointScale() { return g_multiPointScale; }
    void SetMultiPointScale(float scale) {
        if (scale < 0.0f) scale = 0.0f;
        if (scale > 100.0f) scale = 100.0f;
        g_multiPointScale = scale;
    }

    bool IsHumanize() { return g_humanize != 0; }
    void SetHumanize(bool enabled) { InterlockedExchange(&g_humanize, enabled ? 1 : 0); }

    float GetHumanizeAmount() { return g_humanizeAmount; }
    void  SetHumanizeAmount(float amount) {
        if (amount < 0.0f) amount = 0.0f;
        if (amount > 1.0f) amount = 1.0f;
        g_humanizeAmount = amount;
    }

    int GetPriority() { return g_priority; }
    void SetPriority(int priority) {
        if (priority < 0 || priority >= Priority_Count) priority = Priority_Crosshair;
        InterlockedExchange(&g_priority, priority);
    }
}