#include "pch.h"
#include "doli_features.h"
#include "doli_bhop_core.hpp"
#include "doli_pixelfinder.h"
#include "doli_feedback.h"
#include "doli_indicators.h"
#include "doli_strafe_core.hpp"
#include "core/input/InputHelper.h"
#include "config/OffsetConfig.h"
#include "render/Renderer.h"
#include "../../../diagnostics/Log.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdarg>
#include <optional>
#include <vector>

namespace Doli {

    static Settings g_settings{};
    Settings& settings() { return g_settings; }

    // ---- Camera keep (silent pixel surf) -------------------------------------------------------
    namespace {
        ULONGLONG g_cameraKeepUntil = 0;
        bool g_haveKeptCamera = false;
        math::vector3 g_keptCamera{};
        float g_keptYaw = 0.f;
        float wrap_yaw(float y) { while (y > 180.f) y -= 360.f; while (y < -180.f) y += 360.f; return y; }
    }
    void keepCamera(float writtenYaw) {
        const uintptr_t addr = OffsetConfig::globals.dwViewAngles;
        if (!addr) return;
        __try {
            g_keptCamera = *reinterpret_cast<math::vector3*>(addr);
            g_keptYaw = writtenYaw;
            g_haveKeptCamera = true;
            g_cameraKeepUntil = GetTickCount64() + 60;
        }
        __except (EXCEPTION_EXECUTE_HANDLER) { g_haveKeptCamera = false; }
    }
    void restoreCameraIfKept() {
        if (!g_haveKeptCamera || !settings().pixelsurf_silent) { g_haveKeptCamera = false; return; }
        const uintptr_t addr = OffsetConfig::globals.dwViewAngles;
        if (!addr || GetTickCount64() >= g_cameraKeepUntil) { g_haveKeptCamera = false; return; }
        __try {
            const math::vector3 cur = *reinterpret_cast<math::vector3*>(addr);
            // Only undo the copy if the camera currently holds the yaw we wrote. If an aimbot or
            // anti-aim moved it since, leave their angles alone.
            if (std::fabs(wrap_yaw(cur.y - g_keptYaw)) > 0.5f) { g_haveKeptCamera = false; return; }
            *reinterpret_cast<math::vector3*>(addr) = g_keptCamera;
        }
        __except (EXCEPTION_EXECUTE_HANDLER) { g_haveKeptCamera = false; }
    }

    bool bind_active(bool enabled, Bind& b) {
        if (!enabled) return false;
        if (b.mode == 0 || b.key == 0) return true; // Always / unbound
        const bool held = (GetAsyncKeyState(b.key) & 0x8000) != 0;
        if (b.mode == 1) return held; // Hold
        if (b.mode == 2) { // Toggle: rising edge flips state
            static std::array<bool, 256> prev{};
            const int idx = b.key & 0xff;
            if (held && !prev[idx]) b.toggled = !b.toggled;
            prev[idx] = held;
            return b.toggled;
        }
        return true;
    }

    // ============================================================================================
    // BHOP  (exact port of feat::run_bhop / bhop.cpp using bhop::Controller)
    // ============================================================================================
    static bhop::Controller g_bhop_controller;

    static std::optional<bhop::Time> recorded(int tick, float frac, int64_t now, const char* what) {
        if (tick < 0) return std::nullopt;
        if (tick > now) {
            static bool warned = false;
            if (!warned) { warned = true; Log("[doli] bhop: the last %s is stamped tick %d, after this command's tick %lld - left out\n", what, tick, (long long)now); }
            return std::nullopt;
        }
        return bhop::Time{ tick, frac };
    }

    static std::vector<bhop::NativeStep> bhop_read_native(proto::base_usercmd_pb* base) {
        std::vector<bhop::NativeStep> out;
        auto snaps = subtick_snapshot(base);
        out.reserve(snaps.size());
        for (const auto& s : snaps) {
            bhop::NativeStep n;
            n.when = s.when;
            n.jump = s.has_button && s.button == static_cast<uint64_t>(Btn::in_jump);
            out.push_back(n);
        }
        return out;
    }

    void run_bhop(Ctx& c) {
        if (!bind_active(settings().bhop, settings().bhopBind) || !c.base) return;

        const int64_t tick = command_tick(c);
        const math::vector3 vel = c.s.has_tick ? c.s.tick_vel : c.s.vel;
        const math::vector3 origin = c.s.has_tick ? c.s.tick_origin : c.s.origin;
        const Env& e = *c.envp;

        bhop::Frame frame{};
        frame.command = static_cast<uint32_t>(c.cmd->command_number);
        frame.tick = tick;
        frame.readable = c.s.valid && tick > 0;
        frame.enabled = true;
        frame.held = c.holding(Btn::in_jump);
        frame.movement_allowed = !Renderer::IsMenuOpen();
        frame.grounded = c.s.on_ground;
        frame.falling = vel.z < 0.f;
        frame.jump_owned_elsewhere = c.jumpbug_active || c.edgebug_active || c.edgebug_owns_jump;
        frame.penalty = e.jump_spam_penalty;
        frame.actual_press = recorded(c.s.jump_press_tick, c.s.jump_press_frac, tick, "jump press");
        frame.landed = recorded(c.s.landed_tick, c.s.landed_frac, tick, "landing");

        bhop::Motion motion;
        motion.origin = { origin.x, origin.y, origin.z };
        motion.velocity = { vel.x, vel.y, vel.z };
        motion.hull.mins = { c.s.mins.x, c.s.mins.y, c.s.mins.z };
        motion.hull.maxs = { c.s.maxs.x, c.s.maxs.y, c.s.maxs.z };
        motion.gravity = e.gravity;
        motion.gravity_scale = c.s.gravity_scale;
        motion.standable_normal = e.standable_normal;

        const auto native = bhop_read_native(c.base);
        bool owns = false, down = false;
        const auto write = [&](const bhop::Batch& batch) {
            std::array<StepSpec, bhop::capacity> specs{};
            for (size_t i = 0; i < batch.count; ++i) {
                const auto& s = batch.steps[i];
                if (s.source >= 0) specs[i] = { s.source, s.when, 0, false };
                else specs[i] = { -1, s.when, static_cast<uint64_t>(Btn::in_jump), s.down };
            }
            if (!subtick_replace(c.base, specs.data(), batch.count)) return false;
            if (batch.owns_jump) set_button(c, Btn::in_jump, batch.jump_down);
            owns = batch.owns_jump;
            down = batch.jump_down;
            return true;
        };

        const auto trace = [&](const bhop::Vec3& a, const bhop::Vec3& b, const bhop::Hull& h) -> std::optional<bhop::Hit> {
            TraceOut t;
            if (!trace_hull(c.s.pawn, c.s.ms,
                math::vector3{ a.x, a.y, a.z }, math::vector3{ b.x, b.y, b.z },
                math::vector3{ h.mins.x, h.mins.y, h.mins.z }, math::vector3{ h.maxs.x, h.maxs.y, h.maxs.z }, t))
                return std::nullopt;
            return bhop::Hit{ t.fraction, { t.normal.x, t.normal.y, t.normal.z }, t.start_solid, t.all_solid };
        };

        const bhop::Result result = g_bhop_controller.run_with_prediction(
            frame, motion, std::span<const bhop::NativeStep>(native.data(), native.size()), trace, write);
        if (result == bhop::Result::restore_required) { g_bhop_controller.reset(); return; }
        if (result != bhop::Result::written || !owns) return;
        c.bhop_active = true;
        Doli::Indicators::fire("BH");
        if (down) c.jump_this_tick = true;
    }

    // ============================================================================================
    // AUTOSTRAFE  (exact port of feat::run_autostrafe / autostrafe.cpp using strafe::Controller)
    // ============================================================================================
    static strafe::Controller g_strafe_controller;

    static std::vector<strafe::NativeStep> strafe_read_native(proto::base_usercmd_pb* base, float fwd_sign, float left_sign) {
        std::vector<strafe::NativeStep> out;
        for (const auto& s : subtick_snapshot(base)) {
            strafe::NativeStep n;
            n.when = s.when;
            n.yaw_delta = s.yaw;
            n.forward_delta = s.has_fwd ? s.fwd * fwd_sign : 0.f;
            n.left_delta = s.has_left ? s.left * left_sign : 0.f;
            out.push_back(n);
        }
        return out;
    }

    void run_autostrafe(Ctx& c) {
        if (!bind_active(settings().autostrafe, settings().strafeBind) || !c.base) return;
        const Env& e = *c.envp;
        const math::vector3 vel = c.s.has_tick ? c.s.tick_vel : c.s.vel;

        // contact this tick via predicted landing
        bool contact = false;
        if (!c.s.on_ground) {
            const math::vector3 origin = c.s.has_tick ? c.s.tick_origin : c.s.origin;
            bhop::Motion m;
            m.origin = { origin.x, origin.y, origin.z };
            m.velocity = { vel.x, vel.y, vel.z };
            m.hull.mins = { c.s.mins.x, c.s.mins.y, c.s.mins.z };
            m.hull.maxs = { c.s.maxs.x, c.s.maxs.y, c.s.maxs.z };
            m.gravity = e.gravity;
            m.gravity_scale = c.s.gravity_scale;
            m.standable_normal = e.standable_normal;
            const auto trace = [&](const bhop::Vec3& a, const bhop::Vec3& b, const bhop::Hull& h) -> std::optional<bhop::Hit> {
                TraceOut t;
                if (!trace_hull(c.s.pawn, c.s.ms,
                    math::vector3{ a.x, a.y, a.z }, math::vector3{ b.x, b.y, b.z },
                    math::vector3{ h.mins.x, h.mins.y, h.mins.z }, math::vector3{ h.maxs.x, h.maxs.y, h.maxs.z }, t))
                    return std::nullopt;
                return bhop::Hit{ t.fraction, { t.normal.x, t.normal.y, t.normal.z }, t.start_solid, t.all_solid };
            };
            contact = bhop::predict_landing(0, m, trace).has_value();
        }

        strafe::Frame frame{};
        frame.command = static_cast<uint32_t>(c.cmd->command_number);
        frame.readable = c.s.valid;
        frame.enabled = true;
        frame.airborne = !c.s.on_ground;
        frame.movement_allowed = !Renderer::IsMenuOpen();
        frame.contact_this_tick = contact;
        frame.using_item = c.holding(Btn::in_use);
        frame.basis_owned_elsewhere = c.view_written || c.pixelsurf_active || c.edgebug_active;
        frame.velocity = { vel.x, vel.y };
        const auto* va = proto::impl_ptr<proto::msg_qangle>(c.base->m_viewangles);
        frame.command_yaw = va ? va->m_y : c.view_yaw;
        frame.opening_forward = c.s.last_cmd_fwd * c.fwd_sign;
        frame.opening_left = c.s.last_cmd_left * c.left_sign;
        frame.forward = c.base->forwardmove() * c.fwd_sign;
        frame.left = c.base->leftmove() * c.left_sign;
        frame.air_accelerate = e.air_accelerate;
        frame.speed_bound = c.s.max_speed;
        frame.air_cap = e.air_max_wishspeed;
        frame.friction = c.s.surface_friction;
        frame.interval = kTickInterval;
        frame.reserved_steps = 0;

        const auto native = strafe_read_native(c.base, c.fwd_sign, c.left_sign);
        size_t turns = 0;
        const auto write = [&](const strafe::Plan& plan) {
            if (plan.count == 0) return false;
            std::array<float, strafe::capacity> when{}, yaw{};
            for (size_t i = 0; i < plan.count; ++i) {
                when[i] = plan.turns[i].when;
                yaw[i] = plan.turns[i].yaw_delta;
            }
            if (!subtick_append_turns(c.base, when.data(), yaw.data(), plan.count)) return false;
            turns = plan.count;
            return true;
        };

        const strafe::Result result = g_strafe_controller.run(
            frame, std::span<const strafe::NativeStep>(native.data(), native.size()), write);
        if (result == strafe::Result::restore_required) g_strafe_controller.reset();
    }

    // ============================================================================================
    // JUMPBUG  (exact port of the jumpbug planner in jumpbug.cpp)
    // ============================================================================================
    namespace jb {
        constexpr float grid = 1.f / 64.f, interval = 1.f / 64.f;
        constexpr size_t capacity = 32;
        constexpr float probe = 2.f, stand_clearance = 1.f, standable = 0.7f, max_contact = 4.f;
        constexpr float highest_press = 1.f - grid, highest_leading = 1.f - 2.f * grid;
        constexpr float landing_offset = 3.f * grid, min_duck_speed = 1.5f;

        struct Motion { math::vector3 origin, velocity, mins, maxs; float gravity, gravity_scale; };
        struct Hit { float fraction = 1.f; math::vector3 normal; bool start_solid = false, all_solid = false; };
        struct Contact { float ticks, fall, drop; };
        static float dot3(const math::vector3& a, const math::vector3& b) { return a.x*b.x + a.y*b.y + a.z*b.z; }
        static float snap(float w) { return (w + 131072.f) - 131072.f; }

        struct NativeStep { float when = 0.f; uint64_t button = 0; bool pressed = false; };
        enum class Shape { in_tick, across, across_jump };
        struct Plan { Shape shape{}; float duck = 0, stand = 0, landing = 0; bool landing_edge = false;
            size_t steps() const { return shape == Shape::in_tick ? (landing_edge ? 6 : 5) : 2; } };
        enum class Key : uint8_t { other, jump, duck };
        struct Step { int source = -1; float when = 0; Key key = Key::other; bool down = false; };
        struct Batch { std::array<Step, capacity> steps{}; size_t count = 0; };
        struct State { bool attempted_this_fall = false; std::optional<int64_t> attempt_jump_tick; std::optional<uint32_t> across_command; };
        struct Frame {
            uint32_t command = 0;
            bool enabled = false, movement_allowed = false, grounded = false, falling = false;
            bool jump_held = false, duck_held = false, ducking = false;
            float penalty = 0, sim_time = 0, duck_speed = 0, last_duck_time = 0, duck_interval = 0;
            std::optional<int64_t> last_jump_tick;
            std::optional<Contact> contact;
        };
        struct Decision { std::optional<Plan> plan; State after; };

        template<class Trace>
        static std::optional<Contact> predict_contact(const Motion& m, Trace&& trace) {
            if (!std::isfinite(m.origin.x) || !std::isfinite(m.velocity.x) || !std::isfinite(m.mins.x) || !std::isfinite(m.maxs.x)
                || m.mins.x >= m.maxs.x || m.mins.y >= m.maxs.y || m.mins.z >= m.maxs.z
                || !std::isfinite(m.gravity) || !std::isfinite(m.gravity_scale) || m.gravity < 0 || m.gravity_scale < 0)
                return std::nullopt;
            math::vector3 velocity = m.velocity;
            velocity.z -= m.gravity * m.gravity_scale * interval;
            const math::vector3 travel{ velocity.x*interval, velocity.y*interval, velocity.z*interval };
            const math::vector3 end{ m.origin.x+travel.x, m.origin.y+travel.y, m.origin.z+travel.z-probe };
            if (!std::isfinite(end.x)) return std::nullopt;
            const auto hit = trace(m.origin, end);
            if (!hit || hit->start_solid || hit->all_solid || !std::isfinite(hit->normal.x)
                || !(hit->fraction > 0 && hit->fraction < 1) || !(hit->normal.z >= standable))
                return std::nullopt;
            const float tick = dot3(hit->normal, travel);
            const float segment = tick - probe * hit->normal.z;
            if (!(tick < 0)) return std::nullopt;
            const float ticks = hit->fraction * segment / tick;
            if (!(ticks > 0 && ticks < max_contact)) return std::nullopt;
            return Contact{ ticks, -tick / hit->normal.z, -travel.z };
        }
        static float after_contact(float contact) {
            return std::max(std::min(snap(contact + landing_offset), highest_leading), contact + grid);
        }
        static std::optional<Plan> plan_in_tick(Contact c, float floor, float penalty) {
            if (!(c.fall > 0) || !(c.ticks > 0 && c.ticks < 1.f + probe / c.fall)) return std::nullopt;
            const float duck = std::max(floor, 0.f);
            const float contact = snap(c.ticks);
            const float aimed = c.ticks - stand_clearance / c.fall;
            const float aimed_point = aimed > 0 ? std::floor(aimed / grid) * grid : 0.f;
            const float stand = std::max(std::min(aimed_point, highest_leading), duck + grid);
            if (!(stand < contact) || !(stand <= highest_press)) return std::nullopt;
            if (!((c.ticks - duck) * c.fall > probe)) return std::nullopt;
            const float clearance = (c.ticks - stand) * c.fall;
            if (!(clearance > 0 && clearance < probe)) return std::nullopt;
            const float landing = after_contact(c.ticks < 1.f ? contact : stand);
            if (!(landing > stand) || !(landing <= highest_press)) return std::nullopt;
            return Plan{ Shape::in_tick, duck, stand, landing, (landing - stand) * interval > penalty };
        }
        static std::optional<Plan> plan_across(Contact c, float floor) {
            if (!(c.fall > 0) || !(c.ticks >= 1.f && c.ticks < 1.f + probe / c.fall)) return std::nullopt;
            const float duck = std::max(floor, 0.f);
            if (!((c.ticks - duck) * c.fall > probe) || !(duck + grid <= 1.f)) return std::nullopt;
            if (!((c.ticks - 1.f) * c.fall >= stand_clearance)) return std::nullopt;
            return Plan{ Shape::across, duck, 1.f, 0.f, false };
        }
        static bool duck_ready(const Frame& f) {
            return std::isfinite(f.duck_speed) && std::isfinite(f.last_duck_time) && std::isfinite(f.duck_interval)
                && f.duck_interval >= 0 && f.duck_speed >= min_duck_speed
                && (f.ducking || f.sim_time >= f.last_duck_time + f.duck_interval);
        }
        static Decision decide(const State& state, const Frame& f, float floor, size_t room) {
            Decision result{ {}, state };
            State& next = result.after;
            if (f.grounded || (f.last_jump_tick && state.attempt_jump_tick && *f.last_jump_tick != *state.attempt_jump_tick))
                next.attempted_this_fall = false;
            const bool owed = state.across_command == f.command;
            next.across_command.reset();
            if (!f.enabled || !f.movement_allowed || !f.jump_held || f.duck_held) return result;
            std::optional<Plan> plan;
            if (owed) plan = Plan{ Shape::across_jump };
            else if (!f.grounded && f.contact && (f.falling || f.contact->drop > 0) && !next.attempted_this_fall
                     && duck_ready(f) && std::isfinite(f.penalty) && f.penalty >= 0) {
                if (f.contact->ticks >= 1.f) plan = plan_across(*f.contact, floor);
                if (!plan) plan = plan_in_tick(*f.contact, floor, f.penalty);
            }
            if (!plan || plan->steps() > room) return result;
            if (plan->shape != Shape::across_jump) {
                next.attempted_this_fall = true;
                next.attempt_jump_tick = f.last_jump_tick;
            }
            if (plan->shape == Shape::across) next.across_command = f.command + 1;
            result.plan = plan;
            return result;
        }
        static void emit(const Plan& plan, Batch& b) {
            const auto push = [&](float when, Key key, bool down) {
                if (b.count < capacity) b.steps[b.count++] = { -1, when, key, down };
            };
            switch (plan.shape) {
            case Shape::in_tick:
                push(plan.duck, Key::duck, true); push(plan.stand, Key::duck, false);
                push(plan.stand, Key::jump, false); push(plan.stand, Key::jump, true);
                if (plan.landing_edge) push(plan.landing, Key::jump, false);
                push(plan.landing, Key::jump, true); break;
            case Shape::across:
                push(plan.duck, Key::duck, true); push(1.f, Key::duck, false); break;
            case Shape::across_jump:
                push(0.f, Key::jump, false); push(0.f, Key::jump, true); break;
            }
        }
        static bool merge(const std::vector<NativeStep>& native, const std::optional<Plan>& plan, Batch& output) {
            Batch batch{};
            if (native.size() > capacity) return false;
            for (size_t i = 0; i < native.size(); ++i) {
                const auto& step = native[i];
                if (!std::isfinite(step.when) || step.when < 0 || step.when > 1) return false;
                const Key key = step.button == static_cast<uint64_t>(Btn::in_jump) ? Key::jump
                    : step.button == static_cast<uint64_t>(Btn::in_duck) ? Key::duck : Key::other;
                if (plan && key != Key::other) continue;
                batch.steps[batch.count++] = { static_cast<int>(i), step.when, key, step.pressed };
            }
            if (plan) {
                if (batch.count + plan->steps() > capacity) return false;
                emit(*plan, batch);
            }
            for (size_t i = 1; i < batch.count; ++i) {
                const Step value = batch.steps[i];
                size_t j = i;
                while (j != 0 && batch.steps[j-1].when > value.when) { batch.steps[j] = batch.steps[j-1]; --j; }
                batch.steps[j] = value;
            }
            output = batch;
            return true;
        }

        static State g_state;
        static std::optional<uint32_t> g_command;
        static std::optional<Plan> g_plan;
    }

    void run_jumpbug(Ctx& c) {
        if (!bind_active(settings().jumpbug, settings().jumpbugBind) || !c.base || c.pixelsurf_active || !c.envp) { jb::g_state = {}; jb::g_command.reset(); jb::g_plan.reset(); return; }
        if (!(c.cmd->buttons.value & Btn::in_jump)) return;
        if (c.s.move_type == 9 || c.s.move_type == 7 || c.s.move_type == 8) return;

        std::vector<jb::NativeStep> native;
        for (const auto& s : subtick_snapshot(c.base)) {
            jb::NativeStep n;
            n.when = s.when; n.button = s.has_button ? s.button : 0; n.pressed = s.has_pressed ? s.pressed : false;
            native.push_back(n);
        }
        const uint32_t command = static_cast<uint32_t>(c.cmd->command_number);
        if (!jb::g_command || *jb::g_command != command) {
            jb::Frame f{};
            f.command = command; f.enabled = true; f.movement_allowed = true;
            f.grounded = c.s.on_ground;
            const math::vector3 vel = c.s.has_tick ? c.s.tick_vel : c.s.vel;
            const math::vector3 origin = c.s.has_tick ? c.s.tick_origin : c.s.origin;
            f.falling = vel.z < 0;
            f.jump_held = (c.cmd->buttons.value & Btn::in_jump) != 0;
            f.duck_held = (c.cmd->buttons.value & Btn::in_duck) != 0;
            f.ducking = c.s.duck_amount > 0.5f;
            f.duck_speed = c.s.duck_speed; f.last_duck_time = c.s.last_duck_time;
            f.duck_interval = c.envp->time_between_ducks; f.penalty = c.envp->jump_spam_penalty;
            const int64_t t = command_tick(c);
            f.sim_time = static_cast<float>(t > 0 ? t : 0) * jb::interval;
            if (c.s.last_jump_tick >= 0) f.last_jump_tick = static_cast<int64_t>(c.s.last_jump_tick);
            if (!f.grounded && !f.duck_held) {
                const jb::Motion m{ origin, vel, c.s.mins, c.s.maxs, c.envp->gravity, c.s.gravity_scale };
                f.contact = jb::predict_contact(m, [&](const math::vector3& from, const math::vector3& to) -> std::optional<jb::Hit> {
                    TraceOut t2;
                    if (!trace_hull(c.s.pawn, c.s.ms, from, to, c.s.mins, c.s.maxs, t2)) return std::nullopt;
                    return jb::Hit{ t2.fraction, math::vector3{t2.normal.x, t2.normal.y, t2.normal.z}, t2.start_solid, t2.all_solid };
                });
            }
            float floor = 0;
            for (const auto& s : native) floor = std::max(floor, s.when);
            const size_t room = native.size() < jb::capacity ? jb::capacity - native.size() : 0;
            const jb::Decision decision = jb::decide(jb::g_state, f, floor, room);
            jb::g_command = command; jb::g_plan = decision.plan; jb::g_state = decision.after;
            if (decision.plan) { Doli::Feedback::onJumpBugHit(); Doli::Indicators::fire("JB"); }
        }
        if (!jb::g_plan) return;
        jb::Batch batch{};
        if (!jb::merge(native, jb::g_plan, batch)) return;
        std::array<StepSpec, jb::capacity> specs{};
        for (size_t i = 0; i < batch.count; ++i) {
            const auto& s = batch.steps[i];
            uint64_t button = s.key == jb::Key::jump ? static_cast<uint64_t>(Btn::in_jump)
                : s.key == jb::Key::duck ? static_cast<uint64_t>(Btn::in_duck) : 0;
            specs[i] = { s.source, s.when, button, s.down };
        }
        if (subtick_replace(c.base, specs.data(), batch.count)) c.jumpbug_active = true;
    }

    // ============================================================================================
    // QUICK STOP  (exact port of quickstop.cpp)
    // ============================================================================================
    void run_quickstop(Ctx& c) {
        if (!bind_active(settings().quickstop, settings().quickstopBind) || !c.base) return;
        if (c.s.move_type == 9 || c.s.move_type == 7) return;
        if (!c.s.on_ground || c.holding(Btn::in_jump) || c.jump_this_tick) return;
        const math::vector3 vel = c.s.has_tick ? c.s.tick_vel : c.s.vel;
        if (std::sqrt(vel.x*vel.x + vel.y*vel.y) < 20.f) return;
        const float yaw = c.view_yaw * (3.14159265358979323846f / 180.f);
        const float forward_speed = vel.x * std::cos(yaw) + vel.y * std::sin(yaw);
        const float left_speed = -vel.x * std::sin(yaw) + vel.y * std::cos(yaw);
        float forward = c.user_fwd, left = c.user_left;
        if (!c.holding(Btn::in_forward) && !c.holding(Btn::in_back)) {
            if (forward_speed > 18.f) forward = -1.f; else if (forward_speed < -18.f) forward = 1.f;
        }
        if (!c.holding(Btn::in_moveleft) && !c.holding(Btn::in_moveright)) {
            if (left_speed > 18.f) left = -1.f; else if (left_speed < -18.f) left = 1.f;
        }
        if (forward == c.user_fwd && left == c.user_left) return;
        set_move(c, forward, left);
        set_move_keys(c, forward, left);
    }

    // ============================================================================================
    // EDGE JUMP  (exact port of edge.cpp — 4 corner rays over a drop)
    // ============================================================================================
    static float edge_scan_offset() { return settings().edgejump_safety ? 13.f : 14.f; }
    void run_edgejump(Ctx& c) {
        if (!bind_active(settings().edgejump, settings().edgejumpBind) || !c.base) return;
        if (!c.s.on_ground || c.jump_this_tick || c.bhop_active || (c.cmd->buttons.value & Btn::in_jump)) return;
        if (c.s.move_type == 9) return;
        // 4 corner rays from the ORIGIN
        constexpr float kDepth = 30.f, kClear = 0.98f;
        const float off = edge_scan_offset();
        const math::vector3 corners[4] = {
            {c.s.origin.x-off, c.s.origin.y-off, c.s.origin.z-kDepth},
            {c.s.origin.x-off, c.s.origin.y+off, c.s.origin.z-kDepth},
            {c.s.origin.x+off, c.s.origin.y-off, c.s.origin.z-kDepth},
            {c.s.origin.x+off, c.s.origin.y+off, c.s.origin.z-kDepth},
        };
        for (const auto& corner : corners) {
            TraceOut t;
            if (!trace_hull(c.s.pawn, c.s.ms, c.s.origin, corner, {}, {}, t)) return;
            if (!(t.fraction > kClear)) return;
        }
        set_button(c, Btn::in_jump, true);
        c.jump_this_tick = true;
        Doli::Indicators::fire("LEJ");
    }

    // ============================================================================================
    // MOONWALK  (exact port of moonwalk.cpp)
    // ============================================================================================
    namespace mw {
        constexpr float kLastWhen = 63.f/64.f, kMaxAnalog = 2.f, kImpulseScale = 0.5f, kImpulseDecay = 0.8f;
        constexpr int kMaxAttempts = 12, kMaxSteps = 32;
        constexpr float kEpsilon = 1e-4f;
        constexpr uint64_t kAttack = 1ull << 0, kAttack2 = 1ull << 11;
        struct Slid { bool done = false, cur = false; int64_t tick = -1; bool have = false;
            void begin(int64_t t) { bool fresh = t <= 0 || t != tick; if (fresh && have) done = cur; tick = t; have = true; cur = done; }
            void reset() { *this = Slid{}; }
        };
        static Slid g_slid;
        struct Steps { bool ok = true; float sum_f = 0, sum_l = 0; float peak_f[kMaxSteps+1]{}, peak_l[kMaxSteps+1]{}; int n = 0; };
        static Steps read_steps(proto::base_usercmd_pb* base) {
            Steps st;
            auto snaps = subtick_snapshot(base);
            st.n = static_cast<int>(snaps.size());
            if (st.n < 0 || st.n > kMaxSteps) { st.ok = false; return st; }
            for (int i = 0; i < st.n; ++i) {
                const auto& s = snaps[i];
                if (!(s.when < kLastWhen) || (s.button & (kAttack|kAttack2))) st.ok = false;
                if (s.has_fwd) st.sum_f += s.fwd;
                if (s.has_left) st.sum_l += s.left;
                st.peak_f[i] = st.sum_f; st.peak_l[i] = st.sum_l;
            }
            return st;
        }
        static bool make_consistent(Ctx& c, const Steps& st) {
            const float fix_f = c.base->forwardmove() - (c.s.last_cmd_fwd + st.sum_f);
            const float fix_l = c.base->leftmove() - (c.s.last_cmd_left + st.sum_l);
            if (std::fabs(fix_f) <= kEpsilon && std::fabs(fix_l) <= kEpsilon) return true;
            return subtick_add_analog(c.base, 0.f, std::fabs(fix_f) > kEpsilon ? fix_f : 0.f,
                                      std::fabs(fix_l) > kEpsilon ? fix_l : 0.f);
        }
    }
    void run_moonwalk(Ctx& c) {
        if (!c.base) return;
        mw::g_slid.begin(command_tick(c));
        const bool slid_last = mw::g_slid.done;
        mw::g_slid.cur = false;
        const auto restore = [&]() {
            if (!slid_last) return;
            const mw::Steps st = mw::read_steps(c.base);
            if (st.n < mw::kMaxSteps) mw::make_consistent(c, st);
        };
        if (!bind_active(settings().moonwalk, settings().moonwalkBind) || !c.s.on_ground || c.s.move_type == 9 || c.s.move_type == 7
            || c.jump_this_tick || c.bhop_active || ((c.user_buttons | c.cmd->buttons.value) & (mw::kAttack|mw::kAttack2))) {
            restore(); return;
        }
        const mw::Steps st = mw::read_steps(c.base);
        if (!st.ok || st.n + 2 > mw::kMaxSteps) { restore(); return; }
        float move_f = c.base->forwardmove(), move_l = c.base->leftmove();
        float wish_f = move_f, wish_l = move_l;
        if (std::fabs(wish_f) + std::fabs(wish_l) < mw::kEpsilon) { restore(); return; }
        const float fix_f = move_f - (c.s.last_cmd_fwd + st.sum_f);
        const float fix_l = move_l - (c.s.last_cmd_left + st.sum_l);
        const float start_f = c.s.last_cmd_fwd + fix_f, start_l = c.s.last_cmd_left + fix_l;
        float peak = std::max(std::fabs(start_f), std::fabs(start_l));
        for (int i = 0; i < st.n; ++i)
            peak = std::max({peak, std::fabs(start_f + st.peak_f[i]), std::fabs(start_l + st.peak_l[i])});
        float scale = mw::kImpulseScale, slide_f = 0, slide_l = 0;
        bool valid = false;
        for (int attempt = 0; attempt < mw::kMaxAttempts && !valid; ++attempt, scale *= mw::kImpulseDecay) {
            slide_f = -wish_f * scale; slide_l = -wish_l * scale;
            valid = std::max({peak, std::fabs(slide_f), std::fabs(slide_l)}) <= mw::kMaxAnalog - mw::kEpsilon;
        }
        if (!valid || !mw::make_consistent(c, st)) { restore(); return; }
        if (!subtick_add_analog(c.base, mw::kLastWhen, slide_f - move_f, slide_l - move_l)) return;
        mw::g_slid.cur = true;
    }

    // ============================================================================================
    // PIXEL SURF  (exact port of the main method in pixelsurf.cpp)
    // ============================================================================================
    namespace ps {
        constexpr float kScanStep = 1.f, kMaxNormalZ = 0.7f, kPlayerRadius = 24.f;
        constexpr float kGroundTrace = 2048.f, kGroundOffset = 8.f, kRetryOffset = 32.f;
        constexpr float kSlipLow = -8.293333f, kSlipHigh = -5.628950f;
        constexpr int kSurfTicks = 2;
        constexpr float kRearmSpeed = 20.f, kFastFall = -28.f;
        constexpr int kHoldTicks = 3;
        constexpr float kAssistRange = 32.f;
        constexpr int kAssistDirs = 16;
        struct Candidate {
            float target_yaw = 0.f, distance = std::numeric_limits<float>::max();
            bool surface_side = false, found = false;
            math::vector3 normal{};
        };
        struct State {
            int64_t tick = -1;
            int surf_ticks = 0, missed = 0;
            bool notified = false;
            Candidate last;
            bool have_last = false;
            bool accel_wrote = false;
        };
        static State g_state;
        static int g_logged = 0;
        static std::int64_t g_lastLogTick = -1000;
        static void pslog(const char* fmt, ...) {
            if (g_logged >= 600) return;
            ++g_logged;
            char buf[512];
            va_list ap;
            va_start(ap, fmt);
            vsnprintf(buf, sizeof(buf), fmt, ap);
            va_end(ap);
            Log("[doli ps] %s\n", buf);
        }
        static float normalize_yaw(float y) { while (y > 180.f) y -= 360.f; while (y < -180.f) y += 360.f; return y; }
        static float turn_angle(float speed, bool slipping) {
            if (speed < 60.f) return 10.f;
            const float v = (slipping ? 30.006001f : 29.933001f) / speed;
            return std::asin(std::clamp(v, -1.f, 1.f)) * (180.f / 3.14159265358979323846f);
        }
    }

    void run_pixelsurf(Ctx& c) {
        if (!bind_active(settings().pixelsurf, settings().pixelsurfBind) || !c.base) { ps::g_state = {}; return; }
        if (c.s.on_ground || c.jumpbug_active) { ps::g_state = {}; return; }
        const auto* va = proto::impl_ptr<proto::msg_qangle>(c.base->m_viewangles);
        if (!va) return;

        const math::vector3 vel = c.s.has_tick ? c.s.tick_vel : c.s.vel;
        const math::vector3 origin = c.s.has_tick ? c.s.tick_origin : c.s.origin;
        const float speed = std::sqrt(vel.x*vel.x + vel.y*vel.y);
        const float vz = vel.z;
        // fast fall: only take the command once the fall is at/under kFastFall, unless already holding the slip band.
        if (settings().pixelsurf_fast_fall) {
            const bool holding = ps::g_state.surf_ticks > 0;
            if (!holding && !(vz >= ps::kSlipLow && vz <= ps::kSlipHigh) && vz > ps::kFastFall)
                return;
        }
        const float pitch = va->m_x;
        const float yaw = ps::normalize_yaw(c.view_yaw);
        const bool slipping = vz >= ps::kSlipLow && vz <= ps::kSlipHigh;
        const float turn = ps::turn_angle(speed, slipping);
        const bool reversed = speed >= 5.f && std::fabs(ps::normalize_yaw(std::atan2(vel.y, vel.x) * (180.f/3.14159265358979323846f) - yaw)) > 90.f;
        const float view_rad = yaw * (3.14159265358979323846f / 180.f);

        const auto scan = [&](const math::vector3& at, ps::Candidate& best) {
            const float r = 0.70710678f;
            const float dirs[8][2] = {{1.f,0.f},{0.f,1.f},{-1.f,0.f},{0.f,-1.f},{r,r},{-r,r},{-r,-r},{r,-r}};
            best = ps::Candidate{};
            for (const auto& d : dirs) {
                const math::vector3 end{at.x + d[0]*ps::kScanStep, at.y + d[1]*ps::kScanStep, at.z};
                TraceOut t;
                if (!trace_hull(c.s.pawn, c.s.ms, at, end, c.s.mins, c.s.maxs, t)) continue;
                if (!(t.fraction < 1.f) || t.all_solid || !(std::fabs(t.normal.z) < ps::kMaxNormalZ)) continue;
                const float normal_yaw = ps::normalize_yaw(std::atan2(t.normal.y, t.normal.x) * (180.f/3.14159265358979323846f));
                const float normal_rad = normal_yaw * (3.14159265358979323846f / 180.f);
                const bool side = std::sin(normal_rad)*std::cos(view_rad) - std::cos(normal_rad)*std::sin(view_rad) > 0.f;
                const float parallel = ps::normalize_yaw(normal_yaw + (side ? -90.f : 90.f));
                if (std::fabs(ps::normalize_yaw(parallel - yaw)) > static_cast<float>(settings().pixelsurf_fov))
                    continue; // wall's run is further off the view than the FOV setting
                const bool add_turn = slipping ^ reversed ^ side;
                const float target = ps::normalize_yaw(parallel + (add_turn ? turn : -turn));
                const float dx = t.end_pos.x - at.x, dy = t.end_pos.y - at.y;
                const float distance = std::sqrt(dx*dx + dy*dy) - ps::kPlayerRadius;
                if (distance >= best.distance) continue;
                best.target_yaw = target; best.distance = distance;
                best.surface_side = side; best.found = true; best.normal = math::vector3{t.normal.x, t.normal.y, t.normal.z};
            }
        };

        // The assist (source's assist()): a wall within 32u in 16 directions, gone to along it with the side key into it.
        const auto assist = [&]() {
            const float rad = 3.14159265358979323846f / 180.f;
            float b = 2.f;
            math::vector3 n{};
            for (int i = 0; i < ps::kAssistDirs; ++i) {
                const float a = (float)i * (360.f / ps::kAssistDirs) * rad;
                const math::vector3 to{origin.x + std::cos(a) * ps::kAssistRange,
                                       origin.y + std::sin(a) * ps::kAssistRange, origin.z};
                TraceOut t;
                if (!trace_hull(c.s.pawn, c.s.ms, origin, to, c.s.mins, c.s.maxs, t)) continue;
                if (t.all_solid || !(t.fraction < b) || !(std::fabs(t.normal.z) < ps::kMaxNormalZ)) continue;
                b = t.fraction;
                n = math::vector3{t.normal.x, t.normal.y, t.normal.z};
            }
            const float len = std::sqrt(n.x*n.x + n.y*n.y);
            if (b >= 1.f || len < 0.1f) return;
            const float nx = n.x/len, ny = n.y/len;
            const float spd = speed;
            const float heading = spd > 30.f ? std::atan2(vel.y, vel.x) : yaw * rad;
            const float tx = -ny, ty = nx;
            const bool flip = tx*std::cos(heading) + ty*std::sin(heading) < 0.f;
            const float wyaw = std::atan2(flip ? -ty : ty, flip ? -tx : tx) / rad;
            if (std::fabs(ps::normalize_yaw(wyaw - c.view_yaw)) > (float)settings().pixelsurf_fov) return;
            const float lr = (wyaw + 90.f) * rad;
            const float left = (std::cos(lr) * -nx + std::sin(lr) * -ny) > 0.f ? 1.f : -1.f;
            subtick_strip_yaw(c.base);
            auto* va2 = c.base->mutable_viewangles();
            if (va2) va2->set_y(wyaw);
            c.view_written = true;
            c.pixelsurf_active = true;
            if (settings().pixelsurf_free_yaw) keepCamera(wyaw);
            set_move(c, 0.f, left);
            set_move_keys(c, 0.f, left);
        };

        ps::Candidate best;
        scan(origin, best);
        if (!best.found && c.s.has_tick) scan(c.s.origin, best);
        if (!best.found) {
            const math::vector3 ground_end{origin.x, origin.y, origin.z - ps::kGroundTrace};
            TraceOut g;
            if (trace_hull(c.s.pawn, c.s.ms, origin, ground_end, {}, {}, g) && g.fraction < 1.f && !g.all_solid) {
                const float ground_distance = origin.z - g.end_pos.z;
                scan({origin.x - ps::kRetryOffset, origin.y - ps::kRetryOffset, origin.z - ps::kRetryOffset}, best);
                if (!best.found) scan({origin.x, origin.y, origin.z - ground_distance + ps::kGroundOffset}, best);
            }
        }

        const int64_t tick = command_tick(c);
        const bool fresh = tick <= 0 || tick != ps::g_state.tick;
        const bool seen = best.found;
        if (fresh) ps::g_state.missed = seen ? 0 : ps::g_state.missed + 1;
        if (seen) { ps::g_state.last = best; ps::g_state.have_last = true; }
        else if (ps::g_state.have_last && slipping && ps::g_state.missed <= ps::kHoldTicks) best = ps::g_state.last;

        if (fresh) {
            ps::g_state.tick = tick;
            const int before = ps::g_state.surf_ticks;
            ps::g_state.surf_ticks = best.found && slipping ? ps::g_state.surf_ticks + 1 : 0;
            if (vz <= -ps::kRearmSpeed) ps::g_state.notified = false;
            if (before != ps::g_state.surf_ticks && tick - ps::g_lastLogTick > 16) {
                ps::g_lastLogTick = tick;
                ps::pslog("tick %lld: surf_ticks %d -> %d (wall %s, slip %s, vz %.1f, speed %.0f, missed %d)",
                          (long long)tick, before, ps::g_state.surf_ticks, seen ? "yes" : (best.found ? "held" : "no"),
                          slipping ? "yes" : "no", vz, speed, ps::g_state.missed);
            }
        }
        if (!best.found) {
            if (fresh && tick - ps::g_lastLogTick > 64) {
                ps::g_lastLogTick = tick;
                ps::pslog("tick %lld: no wall found (vz %.1f, speed %.0f, missed %d, slipping %s)",
                          (long long)tick, vz, speed, ps::g_state.missed, slipping ? "yes" : "no");
            }
            if (settings().pixelsurf_assist) assist();
            return;
        }
        if (!ps::g_state.notified && ps::g_state.surf_ticks >= ps::kSurfTicks) {
            ps::g_state.notified = true;
            ps::pslog("SURFING - vz %.2f, speed %.0f, yaw %.1f, normal (%.2f, %.2f, %.2f)",
                      vz, speed, best.target_yaw, best.normal.x, best.normal.y, best.normal.z);
            Doli::Indicators::fire("PX");
            if (settings().chatPixelsurf) {
                char msg[128];
                snprintf(msg, sizeof(msg), "pixel surf! speed %.0f vz %.1f", speed, vz);
                Doli::Feedback::chatLine(msg);
            }
        }

        // Set the command's whole-tick yaw (strip existing yaw steps first) and the side key.
        subtick_strip_yaw(c.base);
        auto* out_va = c.base->mutable_viewangles();

        // "acceleration" (source): on the pixel, press forward at the angle phi from the motion toward the wall,
        // cos(phi) = 15/speed, so the air adds the most speed along the wall. The camera stays on the routine's yaw.
        ps::g_state.accel_wrote = false;
        const float nh = std::sqrt(best.normal.x*best.normal.x + best.normal.y*best.normal.y);
        if (settings().pixelsurf_accel && slipping && speed > 30.f && nh > 0.1f) {
            const float vx = vel.x/speed, vy = vel.y/speed;
            float ix = -best.normal.x/nh, iy = -best.normal.y/nh; // into the wall
            const float along = ix*vx + iy*vy;
            ix -= along*vx; iy -= along*vy;
            const float il = std::sqrt(ix*ix + iy*iy);
            if (il > 0.1f) {
                const float cphi = 15.f/speed, sphi = std::sqrt(std::max(0.f, 1.f - cphi*cphi));
                const float wx = cphi*vx + sphi*ix/il, wy = cphi*vy + sphi*iy/il;
                if (out_va) out_va->set_y(std::atan2(wy, wx) * (180.f/3.14159265358979323846f));
                c.view_written = true;
                c.pixelsurf_active = true;
                set_move(c, 1.f, 0.f);
                set_move_keys(c, 1.f, 0.f);
                ps::g_state.accel_wrote = true;
                if (settings().pixelsurf_free_yaw) keepCamera(best.target_yaw);
                return;
            }
        }

        if (out_va) out_va->set_y(best.target_yaw);
        c.view_written = true;
        c.pixelsurf_active = true;
        if (settings().pixelsurf_free_yaw || ps::g_state.accel_wrote) keepCamera(best.target_yaw);
        else if (settings().pixelsurf_silent) keepCamera(best.target_yaw);
        const bool move_right = best.surface_side ^ slipping;
        const float left = move_right ? -1.f : 1.f;
        set_move(c, 0.f, left);
        set_move_keys(c, 0.f, left);
        if (fresh && tick - ps::g_lastLogTick > 8) {
            ps::g_lastLogTick = tick;
            ps::pslog("tick %lld: ACTIVE yaw %.1f -> %.1f, side=%s, slip=%s, vz %.1f, surf_ticks=%d, silent=%s, dist %.1f",
                      (long long)tick, yaw, best.target_yaw, move_right ? "right" : "left",
                      slipping ? "yes" : "no", vz, ps::g_state.surf_ticks,
                      settings().pixelsurf_silent ? "yes" : "no", best.distance);
        }
    }

    // ============================================================================================
    // JUMP STYLES  (exact port of jump_styles.cpp: mini jump / long jump / crouch hop)
    // ============================================================================================
    namespace js {
        static bool g_lj_jumped = false;
        struct Adaptive { bool armed = false; uint64_t key = 0; int64_t tick = 0; };
        static Adaptive g_adaptive;
        static float norm_yaw(float a) { while (a > 180.f) a -= 360.f; while (a < -180.f) a += 360.f; return a; }
    }
    void run_jump_styles(Ctx& c) {
        if (c.edgebug_active || c.pixelsurf_active || !c.base) return;
        Settings& S = settings();
        const bool crouchhopOn = bind_active(S.crouchhop, S.crouchhopBind);
        const bool minijumpOn = bind_active(S.minijump, S.minijumpBind);
        const bool longjumpOn = bind_active(S.longjump, S.longjumpBind);
        const bool user_duck = c.holding(Btn::in_duck);
        const bool jumping = c.s.on_ground && (c.cmd->buttons.value & Btn::in_jump) != 0;

        // Crouch hop: stay crouched in the air while jumping.
        if (crouchhopOn && c.holding(Btn::in_jump) && !user_duck && !c.s.on_ground) {
            set_button(c, Btn::in_duck, true);
            Doli::Indicators::fire("CH");
        }

        // Mini jump: jump + duck same tick, release duck on first air tick.
        if (minijumpOn && !user_duck) {
            if (jumping) { set_button(c, Btn::in_duck, true); Doli::Indicators::fire("MJ"); }
            else if (!c.s.on_ground && c.ticks_in_air <= 1) set_button(c, Btn::in_duck, false);
        }

        // Long jump (botox): crouch held on takeoff tick and the next.
        bool lj_takeoff = false;
        if (longjumpOn) {
            if (c.s.on_ground) js::g_lj_jumped = jumping;
            if (jumping || (!c.s.on_ground && c.ticks_in_air <= (js::g_lj_jumped ? 1 : 2))) {
                set_button(c, Btn::in_duck, true);
                lj_takeoff = jumping || c.ticks_in_air == 1;
                if (lj_takeoff) Doli::Indicators::fire("LJ");
            }
        }

        // Adaptive key cancelling (botox).
        js::Adaptive& a = js::g_adaptive;
        if (!longjumpOn || !S.longjump_adaptive) { a.armed = false; return; }
        const int64_t now = c.tick;
        if (!a.armed && c.s.on_ground) {
            a.key = 0;
            const math::vector3& v = c.s.vel;
            if (std::sqrt(v.x*v.x + v.y*v.y) > 1.f) {
                const float rel = js::norm_yaw(c.view_yaw - std::atan2(v.y, v.x) * (180.f/3.14159265358979323846f));
                if (std::fabs(rel) <= 45.f) a.key = Btn::in_forward;
                else if (std::fabs(rel) >= 135.f) a.key = Btn::in_back;
                else a.key = rel < 0.f ? Btn::in_moveleft : Btn::in_moveright;
            }
        }
        if (!a.armed && lj_takeoff && a.key) { a.armed = true; a.tick = now; }
        if (!a.armed) return;
        const bool stop_let_go = S.longjump_stop_let_go, stop_timed = S.longjump_stop_time;
        const bool stop_landed = S.longjump_stop_landed || (!stop_let_go && !stop_timed);
        const bool landed = now > a.tick && c.s.on_ground;
        if (S.autostrafe || (stop_let_go && !c.holding(a.key)) || (stop_landed && landed) ||
            (stop_timed && now - a.tick >= static_cast<int64_t>(std::lround(S.longjump_adaptive_time / kTickInterval)))) {
            a.armed = false; return;
        }
        float f = c.base->forwardmove() * c.fwd_sign, l = c.base->leftmove() * c.left_sign;
        if (a.key == Btn::in_forward || a.key == Btn::in_back) f = 0.f; else l = 0.f;
        c.cmd->buttons.value &= ~a.key;
        set_move(c, f, l);
    }

    void reset_all() {
        g_bhop_controller.reset();
        g_strafe_controller.reset();
        jb::g_state = {}; jb::g_command.reset(); jb::g_plan.reset();
        mw::g_slid.reset();
        ps::g_state = {};
        js::g_lj_jumped = false;
        js::g_adaptive = {};
        reset_edgebug();
        reset_strafe_one();
        reset_pixelfinder();
        reset_blockbot();
    }

    // ============================================================================================
    // Pipeline
    // ============================================================================================
    static void calibrate(Ctx& c) {
        const uint64_t b = c.user_buttons;
        const auto raw_l = c.base->leftmove(), raw_f = c.base->forwardmove();
        if ((b & Btn::in_moveleft) && !(b & Btn::in_moveright) && std::fabs(raw_l) > 0.5f)
            c.left_sign = raw_l > 0 ? 1.f : -1.f;
        else if ((b & Btn::in_moveright) && !(b & Btn::in_moveleft) && std::fabs(raw_l) > 0.5f)
            c.left_sign = raw_l < 0 ? 1.f : -1.f;
        if ((b & Btn::in_forward) && !(b & Btn::in_back) && std::fabs(raw_f) > 0.5f)
            c.fwd_sign = raw_f > 0 ? 1.f : -1.f;
    }

    void on_create_move(UsercmdLayout* cmd, proto::base_usercmd_pb* base) {
        if (!cmd || !base) return;
        Ctx c;
        c.cmd = cmd; c.base = base;
        c.envp = &env();

        const std::uintptr_t pawn = CombatShared::GetLocalPawn();
        if (!pawn || !read_pawn_state(pawn, c.s) || !movement_supported(c.s)) { reset_all(); return; }

        c.user_buttons = cmd->buttons.value;
        c.user_fwd = base->forwardmove();
        c.user_left = base->leftmove();
        const auto* va = proto::impl_ptr<proto::msg_qangle>(base->m_viewangles);
        c.view_yaw = va ? va->m_y : 0.f;
        c.tick = command_tick(c);

        calibrate(c);

        if (!settings().master) { reset_all(); return; } // source's movement master switch

        // Source order: pixelsurf / edgebug (claim the tick), then the rest.
        if (settings().pixelsurf_method == 1) run_pixelsurf_second(c);
        else run_pixelsurf(c);
        if (settings().edgebug_method == 1) run_edgebug_s1(c);
        else run_edgebug(c);
        run_jumpbug(c);
        run_bhop(c);
        run_edgejump(c);
        run_quickstop(c);
        run_moonwalk(c);
        run_fastladder(c);
        run_jump_styles(c);
        run_autostrafe(c);
        run_blockbot(c);

        // Pixel finder scan (visual overlay only, writes no inputs).
        run_pixelfinder(c);
    }

} // namespace Doli
