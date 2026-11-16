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
    static volatile LONG g_autoStrafe = 0;
    static volatile LONG g_airStrafe = 0;
    static volatile LONG g_quickPeek = 0;
    static volatile LONG g_quickPeekMode = (LONG)PeekMode::Toggle;
    static volatile LONG g_quickPeekKey = 'C';

    static float g_quickPeekColor[4] = { 0.659f, 0.333f, 0.969f, 0.90f };

    namespace Btn = cstypes::command_buttons;

    static constexpr std::uintptr_t kDirMask =
        Btn::in_forward | Btn::in_back | Btn::in_moveleft | Btn::in_moveright;


    struct StrafeState {
        std::uintptr_t lastButtons = 0;
        std::uintptr_t lastPressed = 0;
        bool sideSwitch = false;
    };
    static StrafeState g_strafe{};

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

    static CvarCache g_airaccelerate{};
    static CvarCache g_airMaxWishspeed{};
    static CvarCache g_gravity{};
    static CvarCache g_staminaRecovery{};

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


    static void TrackInput(std::uintptr_t currentButtons, std::uintptr_t button) {
        const std::uintptr_t moveleft = Btn::in_moveleft;
        const std::uintptr_t moveright = Btn::in_moveright;
        const std::uintptr_t forward = Btn::in_forward;
        const std::uintptr_t back = Btn::in_back;

        const bool fresh = (currentButtons & button)
            && (!(g_strafe.lastButtons & button)
                || (button & moveleft && !(g_strafe.lastPressed & moveright))
                || (button & moveright && !(g_strafe.lastPressed & moveleft))
                || (button & forward && !(g_strafe.lastPressed & back))
                || (button & back && !(g_strafe.lastPressed & forward)));

        if (fresh) {
            if (button & moveleft) g_strafe.lastPressed &= ~moveright;
            else if (button & moveright) g_strafe.lastPressed &= ~moveleft;
            else if (button & forward) g_strafe.lastPressed &= ~back;
            else if (button & back) g_strafe.lastPressed &= ~forward;

            g_strafe.lastPressed |= button;
        }
        else if (!(currentButtons & button)) {
            g_strafe.lastPressed &= ~button;
        }
    }

    static void RotateMovement(proto::base_usercmd_pb* base, float targetYaw, float viewYaw) {
        const float forwardMove = base->forwardmove();
        const float sideMove = base->leftmove();

        math::vector3 targetFwd{}, targetRight{};
        math::helpers::angle_vectors_2d(targetYaw, targetFwd, targetRight);

        math::vector3 viewFwd{}, viewRight{};
        math::helpers::angle_vectors_2d(viewYaw, viewFwd, viewRight);

        const math::vector3 tf = targetFwd * forwardMove;
        const math::vector3 tr = targetRight * sideMove;

        const float correctedForward = viewFwd.dot(tf) + viewFwd.dot(tr);
        const float correctedSide = viewRight.dot(tf) + viewRight.dot(tr);

        base->set_forwardmove(std::clamp(-correctedForward, -1.0f, 1.0f));
        base->set_leftmove(std::clamp(-correctedSide, -1.0f, 1.0f));
    }

    static void DoAirStrafe(UsercmdLayout* cmd, proto::base_usercmd_pb* base,
        std::uintptr_t pawn, bool requireInput) {
        const std::uintptr_t currentButtons = cmd->buttons.value;

        if (currentButtons & Btn::in_sprint) return;
        if (requireInput && !(currentButtons & kDirMask)) return;

        auto* moves = base->mutable_subtick_moves();
        if (!moves) return;

        TrackInput(currentButtons, Btn::in_moveleft);
        TrackInput(currentButtons, Btn::in_moveright);
        TrackInput(currentButtons, Btn::in_forward);
        TrackInput(currentButtons, Btn::in_back);

        float yawOffset = 0.0f;
        if (g_strafe.lastPressed & Btn::in_moveleft) yawOffset += 90.0f;
        if (g_strafe.lastPressed & Btn::in_moveright) yawOffset -= 90.0f;
        if (g_strafe.lastPressed & Btn::in_forward) yawOffset *= 0.5f;
        else if (g_strafe.lastPressed & Btn::in_back) yawOffset = -yawOffset * 0.5f + 180.0f;

        const std::uintptr_t movementServices = OffsetConfig::fields.m_pMovementServices
            ? SafeReadPtr(pawn + OffsetConfig::fields.m_pMovementServices)
            : 0;

        float maxSpeed = 250.0f;
        float surfaceFriction = 1.0f;
        float stamina = 0.0f;
        if (movementServices >= 0x10000) {
            const std::uint32_t maxSpeedOff = SCHEMA("CPlayer_MovementServices", "m_flMaxspeed"_hash);
            const std::uint32_t frictionOff = SCHEMA("CPlayer_MovementServices_Humanoid", "m_flSurfaceFriction"_hash);
            const std::uint32_t staminaOff = SCHEMA("CCSPlayer_MovementServices", "m_flStamina"_hash);
            if (maxSpeedOff) {
                const float v = SafeReadF32(movementServices + maxSpeedOff);
                if (v > 1.0f && v < 2048.0f) maxSpeed = v;
            }
            if (frictionOff) {
                const float v = SafeReadF32(movementServices + frictionOff);
                if (v > 0.0f && v < 4.0f) surfaceFriction = v;
            }
            if (staminaOff) stamina = SafeReadF32(movementServices + staminaOff);
        }

        const float viewYaw = ReadCameraYaw();

        const float savedForward = base->forwardmove();
        const float savedLeft = base->leftmove();

        Vec3 velVec = OffsetConfig::fields.m_vecAbsVelocity
            ? SafeReadVec3(pawn + OffsetConfig::fields.m_vecAbsVelocity)
            : Vec3{};

        math::vector3 velocity{ velVec.x, velVec.y, velVec.z };
        math::vector3 lastImpulses{};
        if (movementServices >= 0x10000) {
            const std::uint32_t impulsesOff = SCHEMA("CPlayer_MovementServices", "m_vecLastMovementImpulses"_hash);
            if (impulsesOff) {
                const Vec3 li = SafeReadVec3(movementServices + impulsesOff);
                lastImpulses = math::vector3{ li.x, li.y, li.z };
            }
        }

        if (lastImpulses.y < 0.0f) g_strafe.sideSwitch = false;
        else if (lastImpulses.y > 0.0f) g_strafe.sideSwitch = true;

        const float airaccelerate = g_airaccelerate.read("sv_airaccelerate", 10.0f);
        const float airMaxWishspeed = g_airMaxWishspeed.read("sv_air_max_wishspeed", 30.0f);
        const float gravity = g_gravity.read("sv_gravity", 800.0f);
        const float staminaRecovery = g_staminaRecovery.read("sv_staminarecoveryrate", 0.0f);

        constexpr float kPi = std::numbers::pi_v<float>;
        constexpr int kSubtickCount = 32;
        const float frameTime = cstypes::tick_interval / (float)kSubtickCount;

        for (int i = 0; i < kSubtickCount; ++i) {
            base->set_forwardmove(savedForward);
            base->set_leftmove(savedLeft);

            float speed2d = std::sqrt(velocity.x * velocity.x + velocity.y * velocity.y);

            if (stamina > 0.0f) {
                const float scale = std::clamp(1.0f - stamina / 100.0f, 0.0f, 1.0f);
                speed2d *= scale * scale;
                stamina = (std::fmax)(stamina - frameTime * staminaRecovery, 0.0f);
            }

            velocity.z -= gravity * frameTime;

            if (speed2d > 0.0001f) {
                math::vector3 forwardDir{}, rightDir{};
                math::helpers::angle_vectors_2d(viewYaw, forwardDir, rightDir);

                math::vector3 wishDir{
                    forwardDir.x * lastImpulses.x * maxSpeed + rightDir.x * lastImpulses.y * maxSpeed,
                    forwardDir.y * lastImpulses.x * maxSpeed + rightDir.y * lastImpulses.y * maxSpeed,
                    0.0f };

                float wishSpeed = std::sqrt(wishDir.x * wishDir.x + wishDir.y * wishDir.y);
                if (wishSpeed > 0.0001f) {
                    wishDir.x /= wishSpeed;
                    wishDir.y /= wishSpeed;
                    wishDir.z = 0.0f;
                }
                if (wishSpeed > maxSpeed) wishSpeed = maxSpeed;

                const float cappedWish = (std::fmin)(wishSpeed, airMaxWishspeed);
                const float currentSpeed = velocity.x * wishDir.x + velocity.y * wishDir.y;
                const float addSpeed = cappedWish - currentSpeed;

                if (addSpeed > 0.0f) {
                    const float accelSpeed = airaccelerate * maxSpeed * frameTime * surfaceFriction;
                    const float gain = (std::fmin)(accelSpeed * 0.5f, addSpeed);
                    velocity.x += wishDir.x * gain;
                    velocity.y += wishDir.y * gain;
                }
            }

            velocity.z += gravity * frameTime * 0.5f;
            speed2d = std::sqrt(velocity.x * velocity.x + velocity.y * velocity.y);

            if (speed2d >= 10.0f) {
                base->set_forwardmove(0.0f);
                base->set_leftmove(0.0f);

                const float velocityAngle = std::atan2(velocity.y, velocity.x) * (180.0f / kPi);
                const float accelSpeed = airaccelerate * maxSpeed * frameTime * surfaceFriction;
                const float halfAccel = accelSpeed * 0.5f;
                const float optimalFloor = (std::fmax)(halfAccel, airMaxWishspeed - halfAccel);
                const float idealAngle = std::clamp(
                    std::atan(optimalFloor / speed2d) * (180.0f / kPi), 0.0f, 45.0f);

                float targetYaw = viewYaw + yawOffset;
                math::helpers::normalize_angle(targetYaw);

                float velocityDelta = targetYaw - velocityAngle;
                math::helpers::normalize_angle(velocityDelta);

                if ((std::fabs(velocityDelta) > 170.0f && speed2d > 80.0f)
                    || (velocityDelta > idealAngle && speed2d > 80.0f)) {
                    targetYaw = velocityAngle + idealAngle;
                    base->set_leftmove(-1.0f);
                }
                else if (-idealAngle <= velocityDelta || speed2d <= 80.0f) {
                    if (g_strafe.sideSwitch) {
                        targetYaw -= idealAngle;
                        base->set_leftmove(-1.0f);
                    }
                    else {
                        targetYaw += idealAngle;
                        base->set_leftmove(1.0f);
                    }
                }
                else {
                    targetYaw = velocityAngle - idealAngle;
                    base->set_leftmove(1.0f);
                }

                math::helpers::normalize_angle(targetYaw);
                RotateMovement(base, targetYaw, viewYaw);
            }

            auto* step = InputHelper::AcquireSubtickStep(moves);
            if (!step) continue;

            step->set_button(0);
            step->set_pressed(false);
            step->set_when((float)i / (float)kSubtickCount);
            step->set_analog_forward_delta(base->forwardmove() - lastImpulses.x);
            step->set_analog_left_delta(base->leftmove() - lastImpulses.y);

            lastImpulses.x += base->forwardmove() - lastImpulses.x;
            lastImpulses.y += base->leftmove() - lastImpulses.y;

            g_strafe.sideSwitch = !g_strafe.sideSwitch;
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

        const bool anyEnabled = g_bhop || g_autoStrafe || g_airStrafe
            || (g_quickPeek && g_quickPeekKey);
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
        const bool onGround = (flags & cstypes::entity_flags::on_ground) != 0;

        if (g_quickPeek && DoQuickPeek(cmd, base, pawn)) {
            return;
        }

        if (g_bhop) DoBhop(cmd, base, flags);

        if (onGround) return;

        if (g_autoStrafe) {
            DoAirStrafe(cmd, base, pawn, false);
        }
        else if (g_airStrafe) {
            DoAirStrafe(cmd, base, pawn, true);
        }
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
        g_strafe = {};
    }

    bool IsBhop() { return g_bhop != 0; }
    void SetBhop(bool enabled) { InterlockedExchange(&g_bhop, enabled ? 1 : 0); }

    bool IsAutoStrafe() { return g_autoStrafe != 0; }
    void SetAutoStrafe(bool enabled) { InterlockedExchange(&g_autoStrafe, enabled ? 1 : 0); }

    bool IsAirStrafe() { return g_airStrafe != 0; }
    void SetAirStrafe(bool enabled) { InterlockedExchange(&g_airStrafe, enabled ? 1 : 0); }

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