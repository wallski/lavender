#include "pch.h"
#include "Movement.h"
#include "core/hooks/CreateMoveHook.h"
#include "core/input/InputHelper.h"
#include "core/cvar/CVar.h"
#include "core/memory/Proto.h"
#include "core/systems/cstypes.hpp"
#include "core/systems/Tracing.h"
#include "core/systems/schemas/Schemas.h"
#include "core/features/combat/CombatShared.h"
#include "core/features/combat/legit/triggerbot/UsercmdLayout.h"
#include "config/OffsetConfig.h"
#include "render/Renderer.h"
#include "../../math/math.hpp"
#include "../../math/hash.hpp"
#include "imgui.h"
#include <cmath>
#include <numbers>

namespace Movement {

    static volatile LONG g_bhop = 0;
    static volatile LONG g_quickPeek = 0;
    static volatile LONG g_quickPeekMode = (LONG)PeekMode::Toggle;
    static volatile LONG g_quickPeekKey = 'C';

    static float g_quickPeekColor[4] = { 0.659f, 0.333f, 0.969f, 0.90f };

    namespace Btn = cstypes::command_buttons;

    static constexpr std::uintptr_t kDirMask =
        Btn::in_forward | Btn::in_back | Btn::in_moveleft | Btn::in_moveright;


    struct QuickPeekState {
        bool  toggleDown = false;
        bool  armed = false;
        bool  hasOrigin = false;
        bool  returning = false;
        bool  prevAttack = false;
        Vec3  savedOrigin{};

        ULONGLONG returnStartMs = 0;
        float lastDistance = 0.0f;
        int   stuckTicks = 0;
    };
    static QuickPeekState g_peek{};

    static CRITICAL_SECTION g_peekCs;
    static bool g_peekCsReady = false;
    static Vec3 g_renderOrigin{};
    static volatile LONG g_renderHasOrigin = 0;


    static float SafeReadF32(std::uintptr_t addr) {
        __try { return *reinterpret_cast<float*>(addr); }
        __except (EXCEPTION_EXECUTE_HANDLER) { return 0.0f; }
    }

    static std::uint32_t SafeReadU32(std::uintptr_t addr) {
        __try { return *reinterpret_cast<std::uint32_t*>(addr); }
        __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
    }

    static std::uintptr_t SafeReadPtr(std::uintptr_t addr) {
        __try { return *reinterpret_cast<std::uintptr_t*>(addr); }
        __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
    }

    static Vec3 SafeReadVec3(std::uintptr_t addr) {
        Vec3 v{};
        __try {
            v.x = *reinterpret_cast<float*>(addr + 0);
            v.y = *reinterpret_cast<float*>(addr + 4);
            v.z = *reinterpret_cast<float*>(addr + 8);
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {}
        return v;
    }

    static Vec3 GetAbsOrigin(std::uintptr_t pawn) {
        if (!OffsetConfig::fields.m_pGameSceneNode) return Vec3{};
        const std::uintptr_t gsn = SafeReadPtr(pawn + OffsetConfig::fields.m_pGameSceneNode);
        if (gsn < 0x10000) return Vec3{};
        if (!OffsetConfig::fields.m_vecAbsOrigin) return Vec3{};
        return SafeReadVec3(gsn + OffsetConfig::fields.m_vecAbsOrigin);
    }

    static float ReadCameraYaw() {
        const std::uintptr_t va = OffsetConfig::globals.dwViewAngles;
        if (!va) return 0.0f;
        return SafeReadF32(va + 4);
    }

    struct CvarCache {
        CConVar* ptr = nullptr;
        ULONGLONG lastRetry = 0;

        float read(const char* name, float fallback) {
            if (!this->ptr) {
                const ULONGLONG now = GetTickCount64();
                if ((now - this->lastRetry) > 500) {
                    this->lastRetry = now;
                    this->ptr = CVar::Find(name);
                }
            }
            if (!this->ptr) return fallback;
            __try { return this->ptr->m_value.f; }
            __except (EXCEPTION_EXECUTE_HANDLER) { return fallback; }
        }
    };

    static bool IsGameFocused() {
        HWND fg = GetForegroundWindow();
        if (!fg) return false;
        DWORD pid = 0;
        GetWindowThreadProcessId(fg, &pid);
        return pid == GetCurrentProcessId();
    }


    static void DoBhop(UsercmdLayout* cmd, proto::base_usercmd_pb* base,
        std::uintptr_t flags) {
        if (!g_bhop) return;

        static CvarCache s_autobhop{};
        if (s_autobhop.read("sv_autobunnyhopping", 0.0f) > 0.5f) return;

        if (!(cmd->buttons.value & Btn::in_jump)) return;

        if (flags & cstypes::entity_flags::on_ground) {
            cmd->buttons.value |= Btn::in_jump;

            auto* moves = base->mutable_subtick_moves();
            if (moves) {
                if (auto* press = InputHelper::AcquireSubtickStep(moves)) {
                    press->set_button(Btn::in_jump);
                    press->set_pressed(true);
                    press->set_when(0.0f);
                    press->set_analog_forward_delta(0.0f);
                    press->set_analog_left_delta(0.0f);
                }
                if (auto* release = InputHelper::AcquireSubtickStep(moves)) {
                    release->set_button(Btn::in_jump);
                    release->set_pressed(false);
                    release->set_when(1.0f);
                    release->set_analog_forward_delta(0.0f);
                    release->set_analog_left_delta(0.0f);
                }
            }
        }
        else {
            cmd->buttons.value &= ~Btn::in_jump;
        }
    }


    static void PublishPeekOrigin() {
        if (!g_peekCsReady) return;
        EnterCriticalSection(&g_peekCs);
        g_renderOrigin = g_peek.savedOrigin;
        InterlockedExchange(&g_renderHasOrigin, g_peek.hasOrigin ? 1 : 0);
        LeaveCriticalSection(&g_peekCs);
    }

    static void ClearQuickPeek() {
        g_peek.armed = false;
        g_peek.hasOrigin = false;
        g_peek.returning = false;
        g_peek.prevAttack = false;
        g_peek.savedOrigin = Vec3{};
        g_peek.returnStartMs = 0;
        g_peek.lastDistance = 0.0f;
        g_peek.stuckTicks = 0;
        PublishPeekOrigin();
    }

    static void ResetQuickPeek() {
        ClearQuickPeek();
        g_peek.toggleDown = false;
    }

    static Vec3 GroundSnap(std::uintptr_t pawn, const Vec3& feet) {
        const math::vector3 start{ feet.x, feet.y, feet.z + 64.0f };
        const math::vector3 end{ feet.x, feet.y, feet.z - 8192.0f };

        const Tracing::Filter filter = Tracing::MakeFilter(pawn, 0x1c3003, 4);
        const Tracing::Result tr = Tracing::Trace(start, end, filter);

        if (tr.fraction <= 0.0f || tr.fraction >= 0.997f) return feet;

        Vec3 out{ tr.position.x, tr.position.y, tr.position.z };
        out.z += 1.0f;
        return out;
    }

    static void MirrorMoveButtons(UsercmdLayout* cmd, proto::base_usercmd_pb* base) {
        std::uintptr_t buttons = cmd->buttons.value & ~kDirMask;

        if (base->forwardmove() > 0.0f) buttons |= Btn::in_forward;
        else if (base->forwardmove() < 0.0f) buttons |= Btn::in_back;

        if (base->leftmove() > 0.0f) buttons |= Btn::in_moveleft;
        else if (base->leftmove() < 0.0f) buttons |= Btn::in_moveright;

        cmd->buttons.value = buttons;
    }

    static bool DoQuickPeek(UsercmdLayout* cmd, proto::base_usercmd_pb* base,
        std::uintptr_t pawn) {
        const int key = (int)g_quickPeekKey;
        const bool down = (key != 0) && ((GetAsyncKeyState(key) & 0x8000) != 0);
        const int mode = (int)g_quickPeekMode;

        if (mode == (int)PeekMode::Hold) {
            if (!down) {
                if (g_peek.armed) ClearQuickPeek();
            }
            else if (!g_peek.armed) {
                ClearQuickPeek();
                g_peek.armed = true;
            }
        }
        else {
            if (down && !g_peek.toggleDown) {
                if (g_peek.armed) ClearQuickPeek();
                else { ClearQuickPeek(); g_peek.armed = true; }
            }
        }
        g_peek.toggleDown = down;

        if (!g_peek.armed) return false;

        const Vec3 origin = GetAbsOrigin(pawn);

        if (!g_peek.hasOrigin) {
            g_peek.savedOrigin = GroundSnap(pawn, origin);
            g_peek.hasOrigin = true;
            g_peek.returning = false;
            PublishPeekOrigin();
            return false;
        }

        const float distance = (g_peek.savedOrigin - origin).Length2D();

        if (distance > 600.0f) {
            g_peek.savedOrigin = GroundSnap(pawn, origin);
            g_peek.returning = false;
            g_peek.lastDistance = 0.0f;
            g_peek.stuckTicks = 0;
            PublishPeekOrigin();
            return false;
        }

        const bool attack = (cmd->buttons.value & Btn::in_attack) != 0;
        const bool attackPressed = attack && !g_peek.prevAttack;
        g_peek.prevAttack = attack;

        if (g_peek.returning) {
            const ULONGLONG now = GetTickCount64();

            if (distance <= 5.0f) {
                base->set_forwardmove(0.0f);
                base->set_leftmove(0.0f);
                cmd->buttons.value &= ~kDirMask;

                g_peek.returning = false;
                g_peek.lastDistance = 0.0f;
                g_peek.stuckTicks = 0;
                return true;
            }

            const bool timedOut = (now - g_peek.returnStartMs) > 2500;
            const bool notProgressing = g_peek.stuckTicks > 40;
            if (timedOut || notProgressing) {
                g_peek.returning = false;
                g_peek.lastDistance = 0.0f;
                g_peek.stuckTicks = 0;
                return false;
            }

            if (distance < g_peek.lastDistance - 0.05f) {
                g_peek.lastDistance = distance;
                g_peek.stuckTicks = 0;
            }
            else {
                ++g_peek.stuckTicks;
            }

            const Vec3 toAnchor = g_peek.savedOrigin - origin;
            const float targetYaw = std::atan2(toAnchor.y, toAnchor.x) * (180.0f / std::numbers::pi_v<float>);
            const float yawDiff = (ReadCameraYaw() - targetYaw) * (std::numbers::pi_v<float> / 180.0f);

            const float speed = std::clamp((distance - 2.0f) / 32.0f, 0.20f, 1.0f);

            base->set_forwardmove(std::cos(yawDiff) * speed);
            base->set_leftmove(-std::sin(yawDiff) * speed);

            MirrorMoveButtons(cmd, base);
            return true;
        }

        if (attackPressed && distance > 6.0f) {
            g_peek.returning = true;
            g_peek.returnStartMs = GetTickCount64();
            g_peek.lastDistance = distance;
            g_peek.stuckTicks = 0;
        }

        return false;
    }


    static void OnCreateMoveInternal(void* cmdPtr) {
        UsercmdLayout* cmd = reinterpret_cast<UsercmdLayout*>(cmdPtr);
        if (!cmd) return;

        const bool anyEnabled = g_bhop || (g_quickPeek && g_quickPeekKey);
        if (!anyEnabled) {
            if (g_peek.armed) ResetQuickPeek();
            return;
        }

        if (Renderer::IsMenuOpen() || !IsGameFocused()) {
            const int key = (int)g_quickPeekKey;
            g_peek.toggleDown = (key != 0) && ((GetAsyncKeyState(key) & 0x8000) != 0);
            return;
        }

        const std::uintptr_t pawn = CombatShared::GetLocalPawn();
        if (!pawn) {
            if (g_peek.armed) ResetQuickPeek();
            return;
        }

        proto::base_usercmd_pb* base = nullptr;
        {
            const std::uintptr_t wrapper = reinterpret_cast<std::uintptr_t>(cmd->pb.base);
            if (wrapper >= 0x10000) {
                base = reinterpret_cast<proto::base_usercmd_pb*>(wrapper + 0x10);
            }
        }
        if (!base) return;

        const std::uint32_t flags = OffsetConfig::fields.m_fFlags
            ? SafeReadU32(pawn + OffsetConfig::fields.m_fFlags)
            : 0;

        if (g_quickPeek && DoQuickPeek(cmd, base, pawn)) {
            return;
        }

        if (g_bhop) DoBhop(cmd, base, flags);
    }


    void Render() {
        if (!g_quickPeek || !g_peekCsReady) return;
        if (g_renderHasOrigin == 0) return;

        Vec3 center{};
        EnterCriticalSection(&g_peekCs);
        center = g_renderOrigin;
        LeaveCriticalSection(&g_peekCs);

        ImDrawList* dl = ImGui::GetBackgroundDrawList();
        if (!dl) return;

        const int r = (int)(g_quickPeekColor[0] * 255.0f);
        const int g = (int)(g_quickPeekColor[1] * 255.0f);
        const int b = (int)(g_quickPeekColor[2] * 255.0f);
        const int a = (int)(g_quickPeekColor[3] * 255.0f);
        const ImU32 col = IM_COL32(r, g, b, a);

        constexpr int kSegments = 40;
        constexpr float kRadius = 9.0f;
        constexpr float kPi = std::numbers::pi_v<float>;

        Vec3 prev{};
        bool prevOk = false;

        for (int i = 0; i <= kSegments; ++i) {
            const float angle = (float)i / (float)kSegments * 2.0f * kPi;
            const Vec3 world{
                center.x + std::cos(angle) * kRadius,
                center.y + std::sin(angle) * kRadius,
                center.z + 1.0f
            };

            Vec3 screen{};
            const bool ok = CombatShared::WorldToScreen(world, screen);
            if (ok && prevOk) {
                dl->AddLine(ImVec2(prev.x, prev.y), ImVec2(screen.x, screen.y), col, 1.5f);
            }
            prev = screen;
            prevOk = ok;
        }

        Vec3 dot{};
        if (CombatShared::WorldToScreen(center, dot)) {
            dl->AddCircleFilled(ImVec2(dot.x, dot.y), 2.5f, col);
        }
    }


    void Initialize() {
        if (!g_peekCsReady) {
            InitializeCriticalSection(&g_peekCs);
            g_peekCsReady = true;
        }
        CreateMoveHook::Register(&OnCreateMoveInternal);
    }

    void Shutdown() {
        ResetQuickPeek();
    }

    bool IsBhop() { return g_bhop != 0; }
    void SetBhop(bool enabled) { InterlockedExchange(&g_bhop, enabled ? 1 : 0); }

    bool IsQuickPeek() { return g_quickPeek != 0; }
    void SetQuickPeek(bool enabled) {
        InterlockedExchange(&g_quickPeek, enabled ? 1 : 0);
        if (!enabled) ResetQuickPeek();
    }

    int GetQuickPeekMode() { return (int)g_quickPeekMode; }
    void SetQuickPeekMode(int mode) {
        if (mode < 0 || mode > 1) mode = 0;
        InterlockedExchange(&g_quickPeekMode, mode);
        ResetQuickPeek();
    }

    int GetQuickPeekKey() { return (int)g_quickPeekKey; }
    void SetQuickPeekKey(int vk) {
        if (vk < 0) vk = 0;
        InterlockedExchange(&g_quickPeekKey, vk);
        ResetQuickPeek();
    }

    float* GetQuickPeekColor() { return g_quickPeekColor; }
    void SetQuickPeekColor(const float color[4]) {
        if (!color) return;
        for (int i = 0; i < 4; ++i) g_quickPeekColor[i] = color[i];
    }
}