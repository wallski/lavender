#include "pch.h"
#include "Aim.h"
#include "../../CombatShared.h"
#include "../../../../../config/OffsetConfig.h"
#include "../../../../../render/Renderer.h"
#include "../../../../../core/systems/Tracing.h"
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

    // Time of the previous Tick() so smoothing can be frame-rate independent.
    static ULONGLONG g_lastTickMs = 0;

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

        if (result.fraction >= 0.97f) return true;
        if (result.hitEntity == targetPawn) return true;
        return false;
    }

    static void RollMultiPoint(float scale) {
        const float theta = Rand01() * 6.2831853f;
        const float radius = std::sqrt(Rand01()) * scale;
        g_mpU = std::cos(theta) * radius;
        g_mpV = std::sin(theta) * radius;
        g_mpNextRoll = GetTickCount64() + kMultiPointRerollMs;
    }

    void Tick() {
        if (g_enabled == 0) return;

        // Frame-rate independent step. dt is measured between Tick() calls so
        // smoothing feels identical at 60 / 144 / 240 fps.
        const ULONGLONG nowMs = GetTickCount64();
        float dt = 1.0f / 60.0f;
        if (g_lastTickMs != 0) dt = (float)(nowMs - g_lastTickMs) / 1000.0f;
        g_lastTickMs = nowMs;
        if (dt <= 0.0f || dt > 0.1f) dt = 1.0f / 60.0f;

        if (Renderer::IsMenuOpen()) return;
        if (!IsGameFocused()) return;
        if ((GetAsyncKeyState(g_key) & 0x8000) == 0) return;

        uintptr_t localPawn = CombatShared::GetLocalPawn();
        if (!localPawn) return;

        Vec3 localEye;
        if (!CombatShared::GetEyePosition(localPawn, localEye)) return;

        Vec3 currentAngles;
        if (!ReadViewAngles(currentAngles)) return;

        const auto enemies = CombatShared::GetEnemiesCached();
        if (enemies.empty()) return;

        const uint32_t mask = (uint32_t)g_hitboxes;
        const float maxFov = g_fov;
        const bool teamCheck = (g_teamCheck != 0);
        const int localTeam = ReadLocalTeam(localPawn);
        const int priority = g_priority;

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
            }
        }

        if (!haveTarget) return;

        const Vec3 targetAngles = CombatShared::CalculateAngle(localEye, chosenPoint);

        Vec3 delta = targetAngles - currentAngles;
        while (delta.y > 180.0f) delta.y -= 360.0f;
        while (delta.y < -180.0f) delta.y += 360.0f;

        const int smooth = g_smooth;
        Vec3 finalAngles = targetAngles;
        if (smooth > 1) {
            // Treat (1 / smooth) as the per-60 fps step and rescale it to the
            // real frame time, so the speed is identical at any frame rate and
            // the exponential curve naturally eases out as it closes in.
            const float per60 = 1.0f / (float)smooth;
            const float factor = 1.0f - std::pow(1.0f - per60, dt * 60.0f);

            finalAngles.x = currentAngles.x + delta.x * factor;
            finalAngles.y = currentAngles.y + delta.y * factor;
            finalAngles.z = 0.0f;

            // Humanize: a touch of wobble only while actually moving, so the
            // crosshair doesn't visibly shake once it has settled.
            if (g_humanize != 0 && (std::fabs(delta.x) > 0.01f || std::fabs(delta.y) > 0.01f)) {
                finalAngles.x += (Rand01() - 0.5f) * g_humanizeAmount;
                finalAngles.y += (Rand01() - 0.5f) * g_humanizeAmount;
            }

            CombatShared::NormalizeAngles(finalAngles);
        }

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