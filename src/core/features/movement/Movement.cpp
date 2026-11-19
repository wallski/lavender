#include "pch.h"
#include "Movement.h"
#include "core/hooks/CreateMoveHook.h"
#include "core/diagnostics/Log.h"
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
        bool  pendingReturn = false;
        bool  prevAttack = false;
        bool  returnRequested = false;
        Vec3  savedOrigin{};

        intptr_t pendingCmd = 0;
        ULONGLONG returnStartMs = 0;
        float lastDistance = 0.0f;
        int   stuckTicks = 0;
        int   lastReturnTick = -1;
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


    static bool PredictLanding(std::uintptr_t pawn, const Vec3& origin, const Vec3& vel,
        float& outWhen) {
        if (vel.z > 0.0f) return false;
        if (origin.x == 0.0f && origin.y == 0.0f && origin.z == 0.0f) return false;
        if (vel.Length() > 3000.0f) return false;

        math::vector3 mins{ -16.0f, -16.0f, 0.0f };
        math::vector3 maxs{ 16.0f, 16.0f, 72.0f };
        const std::uintptr_t col = SafeReadPtr(pawn + OffsetConfig::fields.m_pCollision);
        if (col >= 0x10000) {
            const Vec3 mn = SafeReadVec3(col + OffsetConfig::fields.m_vecMins);
            const Vec3 mx = SafeReadVec3(col + OffsetConfig::fields.m_vecMaxs);
            if (mx.z > 1.0f) {
                mins = math::vector3{ mn.x, mn.y, mn.z };
                maxs = math::vector3{ mx.x, mx.y, mx.z };
            }
        }

        const float kTick = cstypes::tick_interval;
        const math::vector3 start{ origin.x, origin.y, origin.z };
        const math::vector3 end{
            origin.x + vel.x * kTick,
            origin.y + vel.y * kTick,
            origin.z + vel.z * kTick };

        const Tracing::Filter filter = Tracing::MakeFilter(pawn, 0x1c3003, 4);
        const Tracing::Result tr = Tracing::TraceHull(start, end, mins, maxs, filter);
        if (tr.fraction <= 0.0f || tr.fraction >= 1.0f) return false;
        if (tr.normal.z < 0.7f) return false;

        outWhen = tr.fraction;
        return true;
    }

    struct MotionState {
        long long cmd = -1;
        Vec3 origin{};
        Vec3 velocity{};
        bool valid = false;
    };
    static MotionState g_motion{};

    struct JumpProbe {
        int tick = -1;
        int actualTick = 0;
        int usableTick = 0;
        int lastJumpTick = 0;
        int apexPending = 0;
        float actualFrac = 0.0f;
        float usableFrac = 0.0f;
        float lastJumpFrac = 0.0f;
        float velMul = 1.0f;
        float jumpError = 0.0f;
    };

    static int CurrentTick() {
        const std::uintptr_t gv = SafeReadPtr(OffsetConfig::globals.dwGlobalVars);
        if (gv < 0x10000) return -1;
        return static_cast<int>(SafeReadU32(gv + 0x44));
    }

    static JumpProbe ReadJumpProbe(std::uintptr_t pawn) {
        JumpProbe p{};
        p.tick = CurrentTick();
        if (!OffsetConfig::fields.m_pMovementServices) return p;

        const std::uintptr_t svc = SafeReadPtr(pawn + OffsetConfig::fields.m_pMovementServices);
        if (svc < 0x10000) return p;

        p.actualTick = static_cast<int>(SafeReadU32(svc + 0x6C8 + 0x10));
        p.actualFrac = SafeReadF32(svc + 0x6C8 + 0x14);
        p.usableTick = static_cast<int>(SafeReadU32(svc + 0x6C8 + 0x18));
        p.usableFrac = SafeReadF32(svc + 0x6C8 + 0x1C);
        p.lastJumpTick = static_cast<int>(SafeReadU32(svc + 0x700));
        p.lastJumpFrac = SafeReadF32(svc + 0x704);
        p.apexPending = static_cast<int>(SafeReadU32(svc + 0x70C) & 1u);
        p.velMul = SafeReadF32(svc + 0x6A8);
        p.jumpError = SafeReadF32(svc + 0x6AC);
        return p;
    }

    static void UpdateMotion(std::uintptr_t pawn, long long commandNumber) {
        const Vec3 origin = GetAbsOrigin(pawn);
        if (origin.x == 0.0f && origin.y == 0.0f && origin.z == 0.0f) return;

        if (!g_motion.valid) {
            g_motion.cmd = commandNumber;
            g_motion.origin = origin;
            g_motion.valid = true;
            return;
        }
        if (commandNumber <= g_motion.cmd) return;

        const long long ticks = commandNumber - g_motion.cmd;
        const float dt = static_cast<float>(ticks) * cstypes::tick_interval;
        if (dt > 0.0f && dt <= 0.5f) {
            g_motion.velocity = Vec3{
                (origin.x - g_motion.origin.x) / dt,
                (origin.y - g_motion.origin.y) / dt,
                (origin.z - g_motion.origin.z) / dt };
        }
        else {
            g_motion.velocity = Vec3{};
        }
        g_motion.cmd = commandNumber;
        g_motion.origin = origin;
    }

    static long long g_lastJumpPressCmd = -1000;
    static long long g_lastBhopCmd = -1;
    static int g_bhopInvocation = 0;

    static void DoBhop(UsercmdLayout* cmd,
        std::uintptr_t flags, std::uintptr_t pawn) {
        if (!g_bhop) return;

        static CvarCache s_autobhop{};
        if (s_autobhop.read("sv_autobunnyhopping", 0.0f) > 0.5f) return;

        const bool onGround = (flags & cstypes::entity_flags::on_ground) != 0;
        const bool held = (cmd->buttons.value & Btn::in_jump) != 0;
        const bool space = (GetAsyncKeyState(VK_SPACE) & 0x8000) != 0;
        if (!held && !space) return;

        const long long commandNumber = static_cast<long long>(cmd->command_number);
        UpdateMotion(pawn, commandNumber);

        Vec3 vel = g_motion.velocity;
        if (!g_motion.valid && OffsetConfig::fields.m_vecAbsVelocity) {
            vel = SafeReadVec3(pawn + OffsetConfig::fields.m_vecAbsVelocity);
        }

        float when = 0.0f;
        const bool pred = !onGround && PredictLanding(pawn, g_motion.origin, vel, when);

        if (commandNumber != g_lastBhopCmd) {
            g_lastBhopCmd = commandNumber;
            g_bhopInvocation = 0;
        }
        const int invocation = g_bhopInvocation++;

        const bool sticky = (commandNumber == g_lastJumpPressCmd);
        const bool allowed = sticky || (commandNumber - g_lastJumpPressCmd >= 2);
        const bool press = onGround || (pred && allowed);

        if (press) {
            cmd->buttons.value |= Btn::in_jump;
            cmd->buttons.value_changed |= Btn::in_jump;
            g_lastJumpPressCmd = commandNumber;
        }
        else if (!sticky) {
            cmd->buttons.value &= ~Btn::in_jump;
            cmd->buttons.value_changed &= ~Btn::in_jump;
        }

        static volatile LONG s_dbg = 0;
        static int s_lastJumpTick = -1;
        static int s_follow = 0;
        if (s_dbg < 20000) {
            const JumpProbe jp = ReadJumpProbe(pawn);
            const bool jumped = jp.lastJumpTick > 0 && jp.lastJumpTick != s_lastJumpTick;
            if (jumped) {
                s_lastJumpTick = jp.lastJumpTick;
                s_follow = 2;
            }
            if (press || jumped || s_follow > 0) {
                InterlockedIncrement(&s_dbg);
                const float spd = sqrtf(vel.x * vel.x + vel.y * vel.y);
                const Vec3 asv = OffsetConfig::fields.m_vecAbsVelocity
                    ? SafeReadVec3(pawn + OffsetConfig::fields.m_vecAbsVelocity) : Vec3{};
                const float aspeed = sqrtf(asv.x * asv.x + asv.y * asv.y);
                LogFile("[bhop] cmd=%lld n=%d gnd=%d pred=%d when=%.4f spd=%.1f asv=%.1f vz=%.1f press=%d velmul=%.3f err=%.3f t=%d act=%d/%.3f use=%d/%.3f jt=%d/%.3f ap=%d\n",
                    commandNumber, invocation, onGround ? 1 : 0, pred ? 1 : 0, (double)when,
                    (double)spd, (double)aspeed, (double)g_motion.velocity.z,
                    press ? 1 : 0, (double)jp.velMul, (double)jp.jumpError, jp.tick,
                    jp.actualTick, (double)jp.actualFrac,
                    jp.usableTick, (double)jp.usableFrac,
                    jp.lastJumpTick, (double)jp.lastJumpFrac, jp.apexPending);
                if (s_follow > 0) s_follow--;
            }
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
        g_peek.pendingReturn = false;
        g_peek.prevAttack = false;
        g_peek.returnRequested = false;
        g_peek.savedOrigin = Vec3{};
        g_peek.pendingCmd = 0;
        g_peek.returnStartMs = 0;
        g_peek.lastDistance = 0.0f;
        g_peek.stuckTicks = 0;
        g_peek.lastReturnTick = -1;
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
        bool attackPressed = attack && !g_peek.prevAttack;
        if (g_peek.returnRequested) {
            attackPressed = true;
            g_peek.returnRequested = false;
        }
        g_peek.prevAttack = attack;

        if (g_peek.pendingReturn && cmd->command_number != g_peek.pendingCmd) {
            g_peek.pendingReturn = false;
            g_peek.returning = true;
            g_peek.returnStartMs = GetTickCount64();
            g_peek.lastDistance = distance;
            g_peek.stuckTicks = 0;
            g_peek.lastReturnTick = -1;

            LogFile("[quickpeek] return start t=%d cmd=%lld d=%.2f\n",
                CurrentTick(), (long long)cmd->command_number, (double)distance);
        }

        if (g_peek.returning) {
            const ULONGLONG now = GetTickCount64();

            if (distance <= 8.0f) {
                base->set_forwardmove(0.0f);
                base->set_leftmove(0.0f);
                cmd->buttons.value &= ~kDirMask;

                LogFile("[quickpeek] return done t=%d d=%.2f\n",
                    CurrentTick(), (double)distance);

                g_peek.returning = false;
                g_peek.lastDistance = 0.0f;
                g_peek.stuckTicks = 0;
                g_peek.lastReturnTick = -1;
                return true;
            }

            const bool timedOut = (now - g_peek.returnStartMs) > 2000;

            const int tick = CurrentTick();
            if (tick != g_peek.lastReturnTick) {
                g_peek.lastReturnTick = tick;
                if (distance < g_peek.lastDistance - 0.10f) {
                    g_peek.lastDistance = distance;
                    g_peek.stuckTicks = 0;
                }
                else {
                    ++g_peek.stuckTicks;
                }
            }

            const bool notProgressing = g_peek.stuckTicks > 40;
            if (timedOut || notProgressing) {
                LogFile("[quickpeek] return abort t=%d d=%.2f stuck=%d timeout=%d\n",
                    tick, (double)distance, g_peek.stuckTicks, timedOut ? 1 : 0);

                g_peek.returning = false;
                g_peek.lastDistance = 0.0f;
                g_peek.stuckTicks = 0;
                g_peek.lastReturnTick = -1;
                return false;
            }

            const Vec3 toAnchor = g_peek.savedOrigin - origin;
            const float targetYaw = std::atan2(toAnchor.y, toAnchor.x) * (180.0f / std::numbers::pi_v<float>);
            const float yawDiff = (ReadCameraYaw() - targetYaw) * (std::numbers::pi_v<float> / 180.0f);

            const float speed = std::clamp(distance / 14.0f, 0.50f, 1.0f);

            base->set_forwardmove(std::cos(yawDiff) * speed);
            base->set_leftmove(-std::sin(yawDiff) * speed);

            MirrorMoveButtons(cmd, base);
            return true;
        }

        if (attackPressed && distance > 6.0f) {
            g_peek.pendingReturn = true;
            g_peek.pendingCmd = cmd->command_number;
        }

        return false;
    }


    static void OnCreateMoveInternal(void* cmdPtr) {
        UsercmdLayout* cmd = reinterpret_cast<UsercmdLayout*>(cmdPtr);
        static volatile LONG s_cb = 0;
        if (g_bhop && s_cb < 400) {
            InterlockedIncrement(&s_cb);
            LogFile("[bhop] cb cmd=%d menu=%d focus=%d\n",
                cmd ? 1 : 0, Renderer::IsMenuOpen() ? 1 : 0, IsGameFocused() ? 1 : 0);
        }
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

        if (g_bhop) DoBhop(cmd, flags, pawn);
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

    bool IsQuickPeekReturning() { return g_peek.armed && g_peek.returning; }

    void RequestQuickPeekReturn() {
        if (g_quickPeek != 0 && g_peek.armed) g_peek.returnRequested = true;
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