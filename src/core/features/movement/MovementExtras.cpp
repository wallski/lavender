#include "pch.h"
#include "MovementExtras.h"
#include "core/hooks/CreateMoveHook.h"
#include "core/input/InputHelper.h"
#include "core/cvar/CVar.h"
#include "core/memory/Proto.h"
#include "core/systems/systems.hpp"
#include "core/systems/cstypes.hpp"
#include "core/systems/Tracing.h"
#include "core/systems/schemas/Schemas.h"
#include "core/features/combat/CombatShared.h"
#include "core/features/combat/legit/triggerbot/UsercmdLayout.h"
#include "config/OffsetConfig.h"
#include "render/Renderer.h"
#include "../../math/math.hpp"
#include "../../math/hash.hpp"
#include "../../diagnostics/Log.h"
#include <cmath>
#include <numbers>

namespace MovementExtras {

    static Settings g_settings{};

    namespace Btn = cstypes::command_buttons;

    static constexpr std::uintptr_t kDirMask =
        Btn::in_forward | Btn::in_back | Btn::in_moveleft | Btn::in_moveright;

    template <typename T>
    static T SafeRead(uintptr_t address, T fallback = T{}) {
        if (address < 0x10000) return fallback;
        __try { return *reinterpret_cast<T*>(address); }
        __except (EXCEPTION_EXECUTE_HANDLER) { return fallback; }
    }

    static bool IsGameFocused() {
        HWND fg = GetForegroundWindow();
        if (!fg) return false;
        DWORD pid = 0;
        GetWindowThreadProcessId(fg, &pid);
        return pid == GetCurrentProcessId();
    }

    static bool KeyDown(int key) {
        return key != 0 && (GetAsyncKeyState(key) & 0x8000) != 0;
    }

    static void GetCollisionBoxes(uintptr_t pawn, math::vector3& mins, math::vector3& maxs) {
        mins = math::vector3{ -16.0f, -16.0f, 0.0f };
        maxs = math::vector3{ 16.0f, 16.0f, 72.0f };

        const int collOff = SCHEMA("C_BaseModelEntity", "m_Collision"_hash);
        if (!collOff) return;
        const auto minsOff = SCHEMA("CCollisionProperty", "m_vecMins"_hash);
        const auto maxsOff = SCHEMA("CCollisionProperty", "m_vecMaxs"_hash);
        if (!minsOff || !maxsOff) return;

        mins = SafeRead<math::vector3>(pawn + collOff + minsOff, mins);
        maxs = SafeRead<math::vector3>(pawn + collOff + maxsOff, maxs);
        if (maxs.z <= mins.z) { mins = math::vector3{ -16.0f, -16.0f, 0.0f }; maxs = math::vector3{ 16.0f, 16.0f, 72.0f }; }
    }

    static Vec3 GetOrigin(uintptr_t pawn) {
        const auto gsn = SafeRead<uintptr_t>(pawn + OffsetConfig::fields.m_pGameSceneNode);
        if (!gsn) return Vec3{};
        return SafeRead<Vec3>(gsn + OffsetConfig::fields.m_vecAbsOrigin);
    }

    static void SyncDirButtons(UsercmdLayout* cmd, proto::base_usercmd_pb* base) {
        std::uintptr_t buttons = cmd->buttons.value & ~kDirMask;
        if (base->forwardmove() > 0.0f) buttons |= Btn::in_forward;
        else if (base->forwardmove() < 0.0f) buttons |= Btn::in_back;
        if (base->leftmove() > 0.0f) buttons |= Btn::in_moveleft;
        else if (base->leftmove() < 0.0f) buttons |= Btn::in_moveright;
        cmd->buttons.value = buttons;
    }

    static bool EdgeCheck(uintptr_t pawn, const math::vector3& origin, const math::vector3& velocity,
        const math::vector3& mins, const math::vector3& maxs, int ticksAhead)
    {
        math::vector3 predicted = origin;
        predicted.x += velocity.x * cstypes::tick_interval * static_cast<float>(ticksAhead);
        predicted.y += velocity.y * cstypes::tick_interval * static_cast<float>(ticksAhead);

        const math::vector3 start{ predicted.x, predicted.y, predicted.z + 2.0f };
        const math::vector3 end{ predicted.x, predicted.y, predicted.z - 4.0f };

        const auto filter = Tracing::MakeFilter(pawn, 0x1c3003, 4);
        const auto result = Tracing::TraceHull(start, end, mins, maxs, filter);

        const float svStandable = CVar::GetFloat("sv_standable_normal", 0.7f);
        return result.fraction >= 1.0f || result.normal.z < svStandable;
    }

    static void DoSlowwalk(UsercmdLayout* cmd, proto::base_usercmd_pb* base, bool onGround) {
        if (!g_settings.slowwalk || !KeyDown(g_settings.slowwalkKey)) return;
        if (!onGround) return;

        const float fm = base->forwardmove();
        const float sm = base->leftmove();
        if (fm == 0.0f && sm == 0.0f) return;

        const float ratio = static_cast<float>(g_settings.slowwalkSpeed) / 100.0f;
        const float len = std::sqrt(fm * fm + sm * sm);
        if (len < 0.001f) return;

        const float scaled = std::fmin(len, ratio);
        base->set_forwardmove((fm / len) * scaled);
        base->set_leftmove((sm / len) * scaled);
    }

    static void DoEdgeJump(UsercmdLayout* cmd, uintptr_t pawn, const math::vector3& origin,
        const math::vector3& velocity, const math::vector3& mins, const math::vector3& maxs)
    {
        if (!g_settings.edgejump || !KeyDown(g_settings.edgejumpKey)) return;
        if (velocity.length_2d() < 1.0f) return;
        if (EdgeCheck(pawn, origin, velocity, mins, maxs, 0)) return;   // must be grounded under us

        const bool current = EdgeCheck(pawn, origin, velocity, mins, maxs, 1);
        const bool next = EdgeCheck(pawn, origin, velocity, mins, maxs, 2);
        if (next && !current) {
            cmd->buttons.value |= Btn::in_jump;
            cmd->buttons.value_changed |= Btn::in_jump;
        }
    }

    static void DoEdgeStop(UsercmdLayout* cmd, proto::base_usercmd_pb* base, uintptr_t pawn,
        const math::vector3& origin, const math::vector3& velocity, const math::vector3& mins,
        const math::vector3& maxs)
    {
        if (!g_settings.edgestop || !KeyDown(g_settings.edgestopKey)) return;
        if (velocity.length_2d() < 1.0f) return;
        if (EdgeCheck(pawn, origin, velocity, mins, maxs, 0)) return;   // must be grounded under us

        const bool atEdge = EdgeCheck(pawn, origin, velocity, mins, maxs, 1);
        bool approaching = false;
        if (!atEdge) {
            for (int i = 2; i <= 6; ++i) {
                if (EdgeCheck(pawn, origin, velocity, mins, maxs, i)) { approaching = true; break; }
            }
        }
        if (!atEdge && !approaching) return;

        // stop before walking off the edge
        base->set_forwardmove(0.0f);
        base->set_leftmove(0.0f);
        SyncDirButtons(cmd, base);
    }

    static void DoLadder(UsercmdLayout* cmd, proto::base_usercmd_pb* base, uintptr_t pawn) {
        if (!g_settings.fastladder) return;

        const int moveType = SafeRead<int>(pawn + SCHEMA("C_BaseEntity", "m_nActualMoveType"_hash));
        if (moveType != static_cast<int>(cstypes::move_type::ladder)) return;

        const float fm = base->forwardmove();
        const float sm = base->leftmove();
        if (fm == 0.0f && sm == 0.0f) return;

        bool goingUp = false;
        if (std::fabs(fm) > 0.01f) goingUp = fm > 0.0f;
        else {
            math::vector3 view{};
            if (OffsetConfig::globals.dwViewAngles) {
                __try { view = *reinterpret_cast<math::vector3*>(OffsetConfig::globals.dwViewAngles); }
                __except (EXCEPTION_EXECUTE_HANDLER) {}
            }
            goingUp = view.x < 0.0f;
        }

        math::vector3 view{};
        if (OffsetConfig::globals.dwViewAngles) {
            __try { view = *reinterpret_cast<math::vector3*>(OffsetConfig::globals.dwViewAngles); }
            __except (EXCEPTION_EXECUTE_HANDLER) {}
        }
        math::vector3 modified = view;
        modified.x = 89.0f;
        modified.y += goingUp ? -90.0f : 90.0f;
        math::helpers::normalize_angles(modified);

        base->set_forwardmove(-1.0f);
        base->set_leftmove(goingUp ? 1.0f : -1.0f);

        cmd->buttons.value &= ~kDirMask;
        cmd->buttons.value |= Btn::in_back;
        cmd->buttons.value |= goingUp ? Btn::in_moveleft : Btn::in_moveright;

        if (auto* angles = base->mutable_viewangles()) {
            angles->set_x(modified.x);
            angles->set_y(modified.y);
            angles->set_z(0.0f);
        }
    }

    static bool s_jumpbugActiveThisTick = false;

    static void DoJumpbug(UsercmdLayout* cmd, proto::base_usercmd_pb* base, uintptr_t pawn,
        const math::vector3& origin, const math::vector3& velocity, bool onGround,
        const math::vector3& mins, const math::vector3& maxs)
    {
        s_jumpbugActiveThisTick = false;
        if (!g_settings.jumpbug) return;
        if (onGround) return;
        if (velocity.z > 0.0f) return;

        const float svGravity = CVar::GetFloat("sv_gravity", 800.0f);
        const float svStandable = CVar::GetFloat("sv_standable_normal", 0.7f);

        auto vel = velocity;
        vel.z -= svGravity * cstypes::tick_interval;

        const math::vector3 start = origin;
        math::vector3 end{
            origin.x + vel.x * cstypes::tick_interval,
            origin.y + vel.y * cstypes::tick_interval,
            origin.z + vel.z * cstypes::tick_interval - 2.0f
        };

        const auto filter = Tracing::MakeFilter(pawn, 0x1c3003, 4);
        const auto result = Tracing::TraceHull(start, end, mins, maxs, filter);
        if (result.fraction <= 0.0f || result.fraction >= 1.0f) return;
        if (result.normal.z < svStandable) return;

        const float when = std::clamp(std::round(result.fraction * 64.0f) / 64.0f, 1.0f / 64.0f, 63.0f / 64.0f);

        s_jumpbugActiveThisTick = true;
        cmd->buttons.value |= Btn::in_jump | Btn::in_duck;

        if (auto* moves = base->mutable_subtick_moves()) {
            if (auto* duck = InputHelper::AcquireSubtickStep(moves)) {
                duck->set_button(Btn::in_duck);
                duck->set_pressed(true);
                duck->set_when(when);
                duck->set_analog_forward_delta(0.0f);
                duck->set_analog_left_delta(0.0f);
            }
            if (auto* jump = InputHelper::AcquireSubtickStep(moves)) {
                jump->set_button(Btn::in_jump);
                jump->set_pressed(true);
                jump->set_when(when - 1.0f / 64.0f > 0.0f ? when - 1.0f / 64.0f : 0.0f);
                jump->set_analog_forward_delta(0.0f);
                jump->set_analog_left_delta(0.0f);
            }
            if (auto* release = InputHelper::AcquireSubtickStep(moves)) {
                release->set_button(Btn::in_jump);
                release->set_pressed(false);
                release->set_when(when);
                release->set_analog_forward_delta(0.0f);
                release->set_analog_left_delta(0.0f);
            }
        }
    }


    static void DoDuckPeek(UsercmdLayout* cmd, uintptr_t pawn) {
        if (!g_settings.duckpeek) return;

        cmd->buttons.value |= Btn::in_duck;
    }

    static void OnCreateMove(void* cmdPtr) {
        const bool any = g_settings.slowwalk || g_settings.jumpbug
            || g_settings.fastladder || g_settings.edgejump || g_settings.edgestop || g_settings.duckpeek;
        if (!any) return;

        auto* cmd = static_cast<UsercmdLayout*>(cmdPtr);
        if (!cmd) return;
        // CreateMove only runs during gameplay; do not gate movement on window
        // focus (that disabled features while the console had focus).
        if (Renderer::IsMenuOpen()) return;

        const auto pawn = CombatShared::GetLocalPawn();
        if (!pawn) return;

        const uintptr_t baseRaw = reinterpret_cast<std::uintptr_t>(cmd->pb.base);
        auto* base = baseRaw >= 0x10000
            ? reinterpret_cast<proto::base_usercmd_pb*>(baseRaw + proto::message_impl_offset)
            : nullptr;
        if (!base) return;

        const auto& pre = systems::g_prediction.pre();
        const bool onGround = (pre.flags & cstypes::entity_flags::on_ground) != 0;
        const Vec3 originRaw = GetOrigin(pawn);
        const math::vector3 origin{ originRaw.x, originRaw.y, originRaw.z };
        const math::vector3 velocity = pre.networked_velocity;

        math::vector3 mins{}, maxs{};
        GetCollisionBoxes(pawn, mins, maxs);

        const int moveType = SafeRead<int>(pawn + SCHEMA("C_BaseEntity", "m_nActualMoveType"_hash));
        const bool onLadder = moveType == static_cast<int>(cstypes::move_type::ladder);
        const bool noclip = moveType == static_cast<int>(cstypes::move_type::noclip);

        if (!onLadder && !noclip) {
            DoSlowwalk(cmd, base, onGround);
            if (onGround) {
                DoEdgeJump(cmd, pawn, origin, velocity, mins, maxs);
                DoEdgeStop(cmd, base, pawn, origin, velocity, mins, maxs);
            }
        }

        DoLadder(cmd, base, pawn);
        DoJumpbug(cmd, base, pawn, origin, velocity, onGround, mins, maxs);
        DoDuckPeek(cmd, pawn);
    }

    bool Initialize() {
        g_settings = Settings{};
        CreateMoveHook::Register(&OnCreateMove);
        return true;
    }

    void Shutdown() {
        g_settings = Settings{};
    }

    Settings* Get() { return &g_settings; }

    bool IsSlowwalk() { return g_settings.slowwalk; }
    void SetSlowwalk(bool enabled) { g_settings.slowwalk = enabled; }
    bool IsJumpbug() { return g_settings.jumpbug; }
    void SetJumpbug(bool enabled) { g_settings.jumpbug = enabled; }
    bool IsJumpbugActiveThisTick() { return s_jumpbugActiveThisTick; }
    bool IsFastladder() { return g_settings.fastladder; }
    void SetFastladder(bool enabled) { g_settings.fastladder = enabled; }
    bool IsEdgejump() { return g_settings.edgejump; }
    void SetEdgejump(bool enabled) { g_settings.edgejump = enabled; }
    bool IsEdgestop() { return g_settings.edgestop; }
    void SetEdgestop(bool enabled) { g_settings.edgestop = enabled; }
    bool IsDuckpeek() { return g_settings.duckpeek; }
    void SetDuckpeek(bool enabled) { g_settings.duckpeek = enabled; }
}
