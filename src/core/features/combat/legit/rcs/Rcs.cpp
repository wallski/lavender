#include "pch.h"
#include "Rcs.h"
#include "../triggerbot/UsercmdLayout.h"
#include "../../CombatShared.h"
#include "../../../../../core/hooks/CreateMoveHook.h"
#include "../../../../../core/memory/Proto.h"
#include "../../../../../config/OffsetConfig.h"
#include "../../../../../render/Renderer.h"
#include <cmath>
#include <atomic>

namespace Rcs {

    static volatile LONG g_enabled = 0;
    static float g_pitch = 100.0f;
    static float g_yaw = 100.0f;
    static volatile LONG g_startBullet = 1;
    static float g_dampening = 0.0f;

    static constexpr uintptr_t kMessageImplOffset = 0x10;

    static Vec3 g_applied{};
    static volatile LONG g_suppressed = 0;

    static float NormalizeYaw(float yaw) {
        while (yaw > 180.0f) yaw -= 360.0f;
        while (yaw < -180.0f) yaw += 360.0f;
        return yaw;
    }

    static float ClampPitch(float pitch) {
        if (pitch > 89.0f) return 89.0f;
        if (pitch < -89.0f) return -89.0f;
        return pitch;
    }

    static void UnwindGlobal() {
        if (g_applied.x == 0.0f && g_applied.y == 0.0f) {
            g_applied = Vec3{};
            return;
        }
        const uintptr_t va = OffsetConfig::globals.dwViewAngles;
        if (va) {
            __try {
                Vec3* view = reinterpret_cast<Vec3*>(va);
                view->x = ClampPitch(view->x - g_applied.x);
                view->y = NormalizeYaw(view->y - g_applied.y);
            }
            __except (EXCEPTION_EXECUTE_HANDLER) {}
        }
        g_applied = Vec3{};
    }

    static bool ReadPunch(uintptr_t pawn, Vec3& out) {
        out = Vec3{};
        if (!OffsetConfig::fields.m_pAimPunchServices) return false;
        if (!OffsetConfig::fields.m_predictableBaseAngle) return false;

        uintptr_t services = 0;
        __try { services = *reinterpret_cast<uintptr_t*>(pawn + OffsetConfig::fields.m_pAimPunchServices); }
        __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
        if (services < 0x10000) return false;

        __try {
            const Vec3* predictable =
                reinterpret_cast<const Vec3*>(services + OffsetConfig::fields.m_predictableBaseAngle);
            out.x = predictable->x;
            out.y = predictable->y;

            if (OffsetConfig::fields.m_unpredictableBaseAngle) {
                const Vec3* unpredictable =
                    reinterpret_cast<const Vec3*>(services + OffsetConfig::fields.m_unpredictableBaseAngle);
                out.x += unpredictable->x;
                out.y += unpredictable->y;
            }
        }
        __except (EXCEPTION_EXECUTE_HANDLER) { return false; }

        if (!std::isfinite(out.x) || !std::isfinite(out.y)) return false;
        if (out.x > 45.0f || out.x < -45.0f) return false;
        if (out.y > 45.0f || out.y < -45.0f) return false;

        out.x *= 2.0f;
        out.y *= 2.0f;
        return true;
    }

    static void OnCreateMoveInternal(void* cmdPtr) {
        UsercmdLayout* cmd = reinterpret_cast<UsercmdLayout*>(cmdPtr);
        if (!cmd) return;

        if (g_enabled == 0 || Renderer::IsMenuOpen()) {
            UnwindGlobal();
            return;
        }

        if (g_suppressed != 0) {
            g_applied = Vec3{};
            return;
        }

        const uintptr_t pawn = CombatShared::GetLocalPawn();
        if (!pawn) {
            UnwindGlobal();
            return;
        }

        int shots = 0;
        if (OffsetConfig::fields.m_iShotsFired) {
            __try { shots = *reinterpret_cast<int*>(pawn + OffsetConfig::fields.m_iShotsFired); }
            __except (EXCEPTION_EXECUTE_HANDLER) { shots = 0; }
        }

        Vec3 target{};
        if (shots >= g_startBullet) {
            Vec3 punch{};
            if (ReadPunch(pawn, punch)) {
                target.x = -punch.x * (g_pitch * 0.01f);
                target.y = -punch.y * (g_yaw * 0.01f);
            }
        }

        float rate = 1.0f - (g_dampening * 0.01f) * 0.9f;
        if (rate < 0.05f) rate = 0.05f;
        if (rate > 1.0f) rate = 1.0f;

        Vec3 next{};
        next.x = g_applied.x + (target.x - g_applied.x) * rate;
        next.y = g_applied.y + (target.y - g_applied.y) * rate;

        const Vec3 delta{ next.x - g_applied.x, next.y - g_applied.y, 0.0f };
        if (delta.x == 0.0f && delta.y == 0.0f) return;
        if (!std::isfinite(delta.x) || !std::isfinite(delta.y)) { g_applied = Vec3{}; return; }

        proto::msg_qangle* angles = nullptr;
        __try {
            const uintptr_t baseWrapper = reinterpret_cast<uintptr_t>(cmd->pb.base);
            if (baseWrapper >= 0x10000) {
                proto::base_usercmd_pb* base =
                    reinterpret_cast<proto::base_usercmd_pb*>(baseWrapper + kMessageImplOffset);
                angles = proto::impl_ptr<proto::msg_qangle>(base->m_viewangles);
                if (angles) base->m_has_bits.set(0x4u);
            }
        }
        __except (EXCEPTION_EXECUTE_HANDLER) { angles = nullptr; }

        if (!angles) return;

        __try {
            angles->set_x(ClampPitch(angles->m_x + delta.x));
            angles->set_y(NormalizeYaw(angles->m_y + delta.y));
        }
        __except (EXCEPTION_EXECUTE_HANDLER) { return; }

        const uintptr_t va = OffsetConfig::globals.dwViewAngles;
        if (va) {
            __try {
                Vec3* view = reinterpret_cast<Vec3*>(va);
                view->x = ClampPitch(view->x + delta.x);
                view->y = NormalizeYaw(view->y + delta.y);
            }
            __except (EXCEPTION_EXECUTE_HANDLER) {}
        }

        g_applied = next;
    }

    bool Initialize() {
        CreateMoveHook::Register(&OnCreateMoveInternal);
        return true;
    }

    void Shutdown() {
        SetEnabled(false);
        UnwindGlobal();
    }

    bool IsEnabled() { return g_enabled != 0; }
    void SetEnabled(bool enabled) {
        InterlockedExchange(&g_enabled, enabled ? 1 : 0);
        if (!enabled) UnwindGlobal();
    }

    float GetPitch() { return g_pitch; }
    void SetPitch(float percent) {
        if (percent < 0.0f) percent = 0.0f;
        if (percent > 100.0f) percent = 100.0f;
        g_pitch = percent;
    }

    float GetYaw() { return g_yaw; }
    void SetYaw(float percent) {
        if (percent < 0.0f) percent = 0.0f;
        if (percent > 100.0f) percent = 100.0f;
        g_yaw = percent;
    }

    int GetStartBullet() { return g_startBullet; }
    void SetStartBullet(int bullet) {
        if (bullet < 1) bullet = 1;
        if (bullet > 10) bullet = 10;
        InterlockedExchange(&g_startBullet, bullet);
    }

    float GetDampening() { return g_dampening; }
    void SetDampening(float percent) {
        if (percent < 0.0f) percent = 0.0f;
        if (percent > 100.0f) percent = 100.0f;
        g_dampening = percent;
    }

    bool GetPunch(float& pitch, float& yaw) {
        pitch = 0.0f;
        yaw = 0.0f;

        const uintptr_t pawn = CombatShared::GetLocalPawn();
        if (!pawn) return false;

        Vec3 punch{};
        if (!ReadPunch(pawn, punch)) return false;

        pitch = punch.x;
        yaw = punch.y;
        return true;
    }

    bool IsSuppressed() { return g_suppressed != 0; }
    void SetSuppressed(bool suppressed) {
        InterlockedExchange(&g_suppressed, suppressed ? 1 : 0);
    }
}
