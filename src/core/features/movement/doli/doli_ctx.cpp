#include "pch.h"
#include "doli_ctx.h"
#include "core/input/InputHelper.h"
#include "core/cvar/CVar.h"
#include "../../../diagnostics/Log.h"
#include <algorithm>
#include <cmath>

namespace Doli {

    const Env& env() {
        static Env e;
        static ULONGLONG next = 0;
        const ULONGLONG now = GetTickCount64();
        if (now >= next) {
            next = now + 1000;
            e.gravity = CVar::GetFloat("sv_gravity", 800.f);
            e.accelerate = CVar::GetFloat("sv_accelerate", 5.5f);
            e.friction = CVar::GetFloat("sv_friction", 5.2f);
            e.stop_speed = CVar::GetFloat("sv_stopspeed", 80.f);
            e.standable_normal = CVar::GetFloat("sv_standable_normal", 0.7f);
            e.step_size = CVar::GetFloat("sv_stepsize", 18.f);
            e.jump_spam_penalty = CVar::GetFloat("sv_jump_spam_penalty_time", 0.015625f);
            e.time_between_ducks = CVar::GetFloat("sv_timebetweenducks", 0.4f);
            e.air_accelerate = CVar::GetFloat("sv_airaccelerate", 12.f);
            e.air_max_wishspeed = CVar::GetFloat("sv_air_max_wishspeed", 30.f);
        }
        return e;
    }

    bool read_pawn_state(uintptr_t pawn, PawnState& s) {
        s = PawnState{};
        if (!pawn) return false;
        s.pawn = pawn;
        s.health = rd<int>(pawn + SCHEMA("C_BaseEntity", "m_iHealth"_hash));
        s.life = rd<uint8_t>(pawn + SCHEMA("C_BaseEntity", "m_lifeState"_hash), 1);
        if (s.health <= 0 || s.life != 0) return false;

        s.ms = rd<uintptr_t>(pawn + SCHEMA("C_BasePlayerPawn", "m_pMovementServices"_hash));
        const uintptr_t node = rd<uintptr_t>(pawn + SCHEMA("C_BaseEntity", "m_pGameSceneNode"_hash));
        if (!s.ms || !node) return false;

        s.flags = rd<uint32_t>(pawn + SCHEMA("C_BaseEntity", "m_fFlags"_hash));
        s.on_ground = (s.flags & cstypes::entity_flags::on_ground) != 0;
        s.move_type = rd<uint8_t>(pawn + SCHEMA("C_BaseEntity", "m_nActualMoveType"_hash));
        s.water_level = rd<float>(pawn + SCHEMA("C_BaseEntity", "m_flWaterLevel"_hash));

        s.vel = rd<math::vector3>(pawn + SCHEMA("C_BaseEntity", "m_vecAbsVelocity"_hash));
        s.origin = rd<math::vector3>(node + SCHEMA("CGameSceneNode", "m_vecAbsOrigin"_hash));
        const uintptr_t col = pawn + SCHEMA("C_BaseModelEntity", "m_Collision"_hash);
        s.mins = rd<math::vector3>(col + SCHEMA("CCollisionProperty", "m_vecMins"_hash));
        s.maxs = rd<math::vector3>(col + SCHEMA("CCollisionProperty", "m_vecMaxs"_hash));
        if (!std::isfinite(s.origin.x) || !std::isfinite(s.vel.x) || !std::isfinite(s.mins.x) || !std::isfinite(s.maxs.x))
            return false;
        s.speed2d = std::sqrt(s.vel.x * s.vel.x + s.vel.y * s.vel.y);

        // networked velocity/origin, cell-unquantized (exact tick values)
        {
            const uintptr_t v = pawn + SCHEMA("C_BaseEntity", "m_vecVelocity"_hash);
            const auto vx = SCHEMA("CNetworkVelocityVector", "m_vecX"_hash);
            const auto vy = SCHEMA("CNetworkVelocityVector", "m_vecY"_hash);
            const auto vz = SCHEMA("CNetworkVelocityVector", "m_vecZ"_hash);
            const math::vector3 tv{ rd<float>(v + vx), rd<float>(v + vy), rd<float>(v + vz) };
            const uintptr_t o = node + SCHEMA("CGameSceneNode", "m_vecOrigin"_hash);
            const auto ox = SCHEMA("CNetworkOriginCellCoordQuantizedVector", "m_vecX"_hash);
            const auto oy = SCHEMA("CNetworkOriginCellCoordQuantizedVector", "m_vecY"_hash);
            const auto oz = SCHEMA("CNetworkOriginCellCoordQuantizedVector", "m_vecZ"_hash);
            math::vector3 to{ rd<float>(o + ox), rd<float>(o + oy), rd<float>(o + oz) };
            const auto uncell = [](float tickv, float drawn) { return tickv + 1024.f * std::round((drawn - tickv) / 1024.f); };
            to = math::vector3{ uncell(to.x, s.origin.x), uncell(to.y, s.origin.y), uncell(to.z, s.origin.z) };
            const bool sane = std::isfinite(tv.x) && std::isfinite(to.x)
                && (std::sqrt((tv.x-s.vel.x)*(tv.x-s.vel.x)+(tv.y-s.vel.y)*(tv.y-s.vel.y)+(tv.z-s.vel.z)*(tv.z-s.vel.z)) < 120.f)
                && (std::sqrt((to.x-s.origin.x)*(to.x-s.origin.x)+(to.y-s.origin.y)*(to.y-s.origin.y)+(to.z-s.origin.z)*(to.z-s.origin.z)) < 24.f);
            if (sane) { s.tick_vel = tv; s.tick_origin = to; s.has_tick = true; }
        }

        s.duck_amount = rd<float>(s.ms + SCHEMA("CCSPlayer_MovementServices", "m_flDuckAmount"_hash));
        s.ducked = rd<uint8_t>(s.ms + SCHEMA("CCSPlayer_MovementServices", "m_bDucked"_hash)) != 0;
        s.ducking = rd<uint8_t>(s.ms + SCHEMA("CCSPlayer_MovementServices", "m_bDucking"_hash)) != 0;
        s.desires_duck = rd<uint8_t>(s.ms + SCHEMA("CCSPlayer_MovementServices", "m_bDesiresDuck"_hash)) != 0;
        s.duck_speed = rd<float>(s.ms + SCHEMA("CCSPlayer_MovementServices", "m_flDuckSpeed"_hash));
        s.last_duck_time = rd<float>(s.ms + SCHEMA("CCSPlayer_MovementServices", "m_flLastDuckTime"_hash));
        s.last_jump_tick = rd<int>(s.ms + SCHEMA("CCSPlayer_MovementServices", "m_nLastJumpTick"_hash), -1);
        {
            const uintptr_t mj = s.ms + SCHEMA("CCSPlayer_MovementServices", "m_ModernJump"_hash);
            s.landed_tick = rd<int>(mj + SCHEMA("CCSPlayerModernJump", "m_nLastLandedTick"_hash), -1);
            s.landed_frac = rd<float>(mj + SCHEMA("CCSPlayerModernJump", "m_flLastLandedFrac"_hash));
            s.jump_press_tick = rd<int>(mj + SCHEMA("CCSPlayerModernJump", "m_nLastActualJumpPressTick"_hash), -1);
            s.jump_press_frac = rd<float>(mj + SCHEMA("CCSPlayerModernJump", "m_flLastActualJumpPressFrac"_hash));
        }

        const float ms_speed = rd<float>(s.ms + SCHEMA("CPlayer_MovementServices", "m_flMaxspeed"_hash), 250.f);
        s.max_speed = (ms_speed > 1.f && ms_speed < 2000.f) ? ms_speed : 250.f;
        s.surface_friction = rd<float>(s.ms + SCHEMA("CPlayer_MovementServices_Humanoid", "m_flSurfaceFriction"_hash), 1.f);
        if (!(s.surface_friction > 0.f && s.surface_friction < 10.f)) s.surface_friction = 1.f;
        s.gravity_scale = rd<float>(pawn + SCHEMA("C_BaseEntity", "m_flGravityScale"_hash), 1.f);
        if (!(s.gravity_scale > 0.f && s.gravity_scale < 10.f)) s.gravity_scale = 1.f;
        s.fall_velocity = rd<float>(s.ms + SCHEMA("CPlayer_MovementServices_Humanoid", "m_flFallVelocity"_hash));
        s.last_cmd_fwd = rd<float>(s.ms + SCHEMA("CPlayer_MovementServices", "m_flCmdForwardMove"_hash));
        s.last_cmd_left = rd<float>(s.ms + SCHEMA("CPlayer_MovementServices", "m_flCmdLeftMove"_hash));

        s.valid = true;
        return true;
    }

    bool movement_supported(const PawnState& s) {
        switch (s.move_type) {
        case 0: case 7: case 8: case 9: return false;
        default: return !(s.water_level > 0.3f);
        }
    }

    int64_t command_tick(const Ctx& c) {
        if (!c.base) return -1;
        const int ct = c.base->m_client_tick;
        if (ct > 0) return ct;
        const uintptr_t gv = OffsetConfig::globals.dwGlobalVars;
        if (gv) return rd<int>(gv + 0x44); // m_tick_count in GlobalVars (client)
        return -1;
    }

    void set_button(Ctx& c, uint64_t bit, bool on) {
        if (!c.cmd) return;
        if (on) {
            if (!(c.cmd->buttons.value & bit)) {
                c.cmd->buttons.value |= bit;
                c.cmd->buttons.value_changed |= bit;
            }
        } else {
            if (c.cmd->buttons.value & bit) {
                c.cmd->buttons.value &= ~bit;
                c.cmd->buttons.value_changed |= bit;
            }
        }
    }

    void set_move(Ctx& c, float forward, float left) {
        if (!c.base) return;
        // forward/left already in positive=forward/left convention; apply calibrated signs.
        c.base->set_forwardmove(forward * c.fwd_sign);
        c.base->set_leftmove(left * c.left_sign);
    }

    void set_move_keys(Ctx& c, float forward, float left) {
        if (!c.cmd) return;
        std::uintptr_t b = c.cmd->buttons.value & ~(
            Btn::in_forward | Btn::in_back | Btn::in_moveleft | Btn::in_moveright);
        if (forward > 0.f) b |= Btn::in_forward; else if (forward < 0.f) b |= Btn::in_back;
        if (left > 0.f) b |= Btn::in_moveleft; else if (left < 0.f) b |= Btn::in_moveright;
        c.cmd->buttons.value = b;
    }

    void wish_for_heading(const Ctx& c, float heading_deg, float magnitude, float& forward, float& left) {
        const float h = heading_deg * (3.14159265358979323846f / 180.0f);
        const float rel = h - c.view_yaw * (3.14159265358979323846f / 180.0f);
        forward = magnitude * std::cos(rel);
        left = magnitude * std::sin(rel);
    }

    bool trace_hull(uintptr_t pawn, uintptr_t ms, const math::vector3& from, const math::vector3& to,
                    const math::vector3& mins, const math::vector3& maxs, TraceOut& out) {
        if (!pawn || !ms) return false;

        // Mirror the game's own movement trace: the mask comes from the pawn's collision
        // attribute (VPhysicsCollisionAttribute_t::m_nInteractsWith), +0x20 when the "in water"
        // flag (0x10) is set, and collision group 11 (player movement).
        const uintptr_t col = pawn + SCHEMA("C_BaseModelEntity", "m_Collision"_hash);
        uint64_t mask = rd<uint64_t>(col + 0x10 + 0x10); // m_collisionAttribute (0x10) + m_nInteractsWith (0x10)
        const uint32_t flags = rd<uint32_t>(pawn + SCHEMA("C_BaseEntity", "m_fFlags"_hash));
        if (flags & 0x10) mask |= 0x20;

        const auto filter = Tracing::MakePlayerMovementFilter(pawn, mask, 11);
        const auto r = Tracing::TracePlayerBBox(from, to, mins, maxs, filter, ms);
        out.fraction = r.fraction;
        out.normal = sdk::Vec3{r.normal.x, r.normal.y, r.normal.z};
        out.position = sdk::Vec3{r.position.x, r.position.y, r.position.z};
        // The movement source reads the impact point from CGameTrace+0x84 (m_vecEndPos),
        // which the game sets to the contact point. Use the same field here.
        out.end_pos = sdk::Vec3{r.endPos.x, r.endPos.y, r.endPos.z};
        out.all_solid = r.allSolid;
        out.start_solid = (r.fraction <= 0.0f);
        // Reject garbage rather than steering the player with it (source's trace_hull validation).
        if (!std::isfinite(out.fraction) || out.fraction < -0.01f || out.fraction > 1.01f)
            return false;
        if (out.fraction < 1.f) {
            const float n2 = out.normal.x*out.normal.x + out.normal.y*out.normal.y + out.normal.z*out.normal.z;
            if (!(n2 > 0.8f && n2 < 1.2f))
                return false;
        }
        return true;
    }

    // ---- Subtick steps -------------------------------------------------------------------------------------
    std::vector<StepSnap> subtick_snapshot(proto::base_usercmd_pb* base) {
        std::vector<StepSnap> out;
        if (!base) return out;
        auto* f = base->mutable_subtick_moves();
        if (!f) return out;
        const int n = f->size();
        out.reserve(n > 0 ? static_cast<size_t>(n) : 0);
        for (int i = 0; i < n; ++i) {
            auto* s = f->mutable_at(i);
            StepSnap snap;
            if (s) {
                const auto& bits = s->m_has_bits;
                if (bits.test(0x4u)) snap.when = s->when();
                if (bits.test(0x1u)) { snap.button = s->button(); snap.has_button = true; }
                if (bits.test(0x2u)) { snap.pressed = s->pressed(); snap.has_pressed = true; }
                if (bits.test(0x8u)) { snap.fwd = s->analog_forward_delta(); snap.has_fwd = true; }
                if (bits.test(0x10u)) { snap.left = s->analog_left_delta(); snap.has_left = true; }
                if (bits.test(0x20u)) { snap.pitch = s->pitch_delta(); snap.has_pitch = true; }
                if (bits.test(0x40u)) { snap.yaw = s->yaw_delta(); snap.has_yaw = true; }
            }
            out.push_back(snap);
        }
        return out;
    }

    bool subtick_replace(proto::base_usercmd_pb* base, const StepSpec* specs, size_t count) {
        if (!base || (count && !specs)) return false;
        auto* f = base->mutable_subtick_moves();
        if (!f) return false;

        const auto old = subtick_snapshot(base);
        const int n = static_cast<int>(old.size());
        if (n < 0 || n > 512 || count > 512) return false;

        // identity check
        bool identity = count == static_cast<size_t>(n);
        for (size_t i = 0; identity && i < count; ++i) identity = specs[i].source == static_cast<int>(i);
        if (identity) return true;

        std::vector<char> used(n, 0);
        for (size_t i = 0; i < count; ++i) {
            const int s = specs[i].source;
            if (s < 0) continue;
            if (s >= n || used[s]) return false;
            used[s] = 1;
        }

        // Reset the list; AcquireSubtickStep reuses the already-allocated elements in order.
        f->m_current_size = 0;
        for (size_t i = 0; i < count; ++i) {
            const StepSpec& sp = specs[i];
            auto* step = InputHelper::AcquireSubtickStep(f);
            if (!step) return false;
            if (sp.source >= 0) {
                const StepSnap& src = old[sp.source];
                if (src.has_button) step->set_button(src.button);
                if (src.has_pressed) step->set_pressed(src.pressed);
                step->set_when(src.when);
                if (src.has_fwd) step->set_analog_forward_delta(src.fwd);
                if (src.has_left) step->set_analog_left_delta(src.left);
                if (src.has_pitch) step->set_pitch_delta(src.pitch);
                if (src.has_yaw) step->set_yaw_delta(src.yaw);
            } else {
                step->set_button(sp.button);
                step->set_pressed(sp.pressed);
                step->set_when(sp.when);
            }
        }
        return true;
    }

    bool subtick_add_button(proto::base_usercmd_pb* base, uint64_t button, bool pressed, float when) {
        if (!base) return false;
        auto* f = base->mutable_subtick_moves();
        if (!f) return false;
        auto* step = InputHelper::AcquireSubtickStep(f);
        if (!step) return false;
        step->set_button(button);
        step->set_pressed(pressed);
        step->set_when(std::clamp(when, 0.f, 0.9999f));
        return true;
    }

    bool subtick_add_analog(proto::base_usercmd_pb* base, float when, float d_forward, float d_left) {
        if (!base) return false;
        auto* f = base->mutable_subtick_moves();
        if (!f) return false;
        auto* step = InputHelper::AcquireSubtickStep(f);
        if (!step) return false;
        step->set_when(std::clamp(when, 0.f, 0.9999f));
        if (d_forward != 0.f) step->set_analog_forward_delta(d_forward);
        if (d_left != 0.f) step->set_analog_left_delta(d_left);
        return true;
    }

    bool subtick_append_turns(proto::base_usercmd_pb* base, const float* when, const float* yaw, size_t count, const float* pitch) {
        if (!base) return false;
        auto* f = base->mutable_subtick_moves();
        if (!f) return false;
        const size_t start = static_cast<size_t>(f->size());
        for (size_t i = 0; i < count; ++i) {
            auto* step = InputHelper::AcquireSubtickStep(f);
            if (!step) return false;
            step->set_button(0);
            step->set_pressed(false);
            step->set_when(std::clamp(when[i], 0.f, 1.f));
            step->set_analog_forward_delta(0.f);
            step->set_analog_left_delta(0.f);
            step->set_yaw_delta(yaw[i]);
            step->set_pitch_delta(pitch ? pitch[i] : 0.f);
        }
        return f->size() >= static_cast<int>(start + count);
    }

    void subtick_strip_analog(proto::base_usercmd_pb* base) {
        if (!base) return;
        auto* f = base->mutable_subtick_moves();
        if (!f) return;
        for (int i = 0; i < f->size(); ++i) {
            auto* s = f->mutable_at(i);
            if (s) { s->m_has_bits.clear(0x8u); s->m_has_bits.clear(0x10u); }
        }
    }
    void subtick_strip_yaw(proto::base_usercmd_pb* base) {
        if (!base) return;
        auto* f = base->mutable_subtick_moves();
        if (!f) return;
        for (int i = 0; i < f->size(); ++i) {
            auto* s = f->mutable_at(i);
            if (s) s->m_has_bits.clear(0x40u);
        }
    }
    void subtick_strip_pitch(proto::base_usercmd_pb* base) {
        if (!base) return;
        auto* f = base->mutable_subtick_moves();
        if (!f) return;
        for (int i = 0; i < f->size(); ++i) {
            auto* s = f->mutable_at(i);
            if (s) s->m_has_bits.clear(0x20u);
        }
    }
    void subtick_sort(proto::base_usercmd_pb* base) {
        if (!base) return;
        auto* f = base->mutable_subtick_moves();
        if (!f) return;
        // Stable sort by 'when' using typed snapshots, then rewrite in order.
        auto snaps = subtick_snapshot(base);
        if (snaps.size() < 2) return;
        std::stable_sort(snaps.begin(), snaps.end(),
            [](const StepSnap& a, const StepSnap& b) { return a.when < b.when; });
        f->m_current_size = 0;
        for (const auto& s : snaps) {
            auto* step = InputHelper::AcquireSubtickStep(f);
            if (!step) return;
            if (s.has_button) step->set_button(s.button);
            if (s.has_pressed) step->set_pressed(s.pressed);
            step->set_when(s.when);
            if (s.has_fwd) step->set_analog_forward_delta(s.fwd);
            if (s.has_left) step->set_analog_left_delta(s.left);
            if (s.has_pitch) step->set_pitch_delta(s.pitch);
            if (s.has_yaw) step->set_yaw_delta(s.yaw);
        }
    }
    void override_move(proto::base_usercmd_pb* base, float forward, float left, float last_fwd, float last_left) {
        if (!base) return;
        base->set_forwardmove(forward);
        base->set_leftmove(left);
        subtick_add_analog(base, 0.f, forward - last_fwd, left - last_left);
    }

} // namespace Doli
