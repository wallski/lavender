#include "pch.h"
#include "doli_features.h"
#include "doli_edgebug_sim.hpp"
#include "../../../math/hash.hpp"
#include <algorithm>
#include <cmath>

// Classic edge bug — exact port of features/strafe_one.cpp (strafe.one's).
// Two full falls (keys up, crouch held/not), then the crouch switched later;
// the first tick whose fall is cut is the edge bug. Holds that crouch until
// the due tick, then judges whether it caught.
namespace Doli {
namespace {
    constexpr float kSlipLow = -8.293333f, kSlipHigh = -5.628950f;
    constexpr int kMaxRadius = 128, kSwitchLook = 3;
    constexpr float kStandHeight = 72.f, kCrouchHeight = 54.f, kDriftDrop = 2.f;
    constexpr int kTraceBudget = 1200, kSwitchBudget = 1600;

    static bool in_window(float vz) { return vz < 0.f && vz >= kSlipLow && vz <= kSlipHigh; }
    static bool same(const math::vector3& a, const math::vector3& b) {
        return std::fabs(a.x-b.x) < 0.05f && std::fabs(a.y-b.y) < 0.05f && std::fabs(a.z-b.z) < 0.05f;
    }
    struct EbState {
        bool active = false;
        int64_t due = -1, seen_tick = -1, searched_tick = -1, duck_tick = -1, found_tick = -1;
        bool duck = false, pre_duck = false, judge = false;
        math::vector3 seen_origin{}, seen_vel{}, due_origin{}, due_vel{};
        float due_vz = 0.f;
        math::vector3 path[kMaxRadius]{};
        int path_n = 0;
        float lock_yaw = 0.f, lock_pitch = 0.f;
    };
    static EbState g_eb;

    static ebsim::Trace make_trace(const Ctx& c, int& counter, int budget) {
        return [&, counter, budget](const sdk::Vec3& from, const sdk::Vec3& to, const sdk::Vec3& mins,
                                    const sdk::Vec3& maxs, TraceOut& out) mutable {
            if (++counter > budget) return false;
            return trace_hull(c.s.pawn, c.s.ms,
                math::vector3{from.x,from.y,from.z}, math::vector3{to.x,to.y,to.z},
                math::vector3{mins.x,mins.y,mins.z}, math::vector3{maxs.x,maxs.y,maxs.z}, out);
        };
    }
    static ebsim::World make_world(const Ctx& c) {
        ebsim::World w;
        w.gravity = c.s.gravity_scale * (*c.envp).gravity;
        w.standable = (*c.envp).standable_normal;
        w.stand_height = kStandHeight; w.crouch_height = kCrouchHeight;
        w.air_accelerate = (*c.envp).air_accelerate;
        w.air_cap = (*c.envp).air_max_wishspeed;
        w.max_speed = c.s.max_speed > 1.f ? c.s.max_speed : 250.f;
        w.time_between_ducks = (*c.envp).time_between_ducks;
        return w;
    }
    static ebsim::Body make_body(const Ctx& c, int64_t tick, const ebsim::World& w) {
        const auto vel = c.s.has_tick ? c.s.tick_vel : c.s.vel;
        const auto origin = c.s.has_tick ? c.s.tick_origin : c.s.origin;
        ebsim::Body b;
        b.origin = sdk::Vec3{origin.x,origin.y,origin.z};
        b.vel = sdk::Vec3{vel.x,vel.y,vel.z};
        b.mins = sdk::Vec3{c.s.mins.x,c.s.mins.y,c.s.mins.z};
        b.maxs = sdk::Vec3{c.s.maxs.x,c.s.maxs.y,c.s.maxs.z};
        b.crouched = c.s.maxs.z < kStandHeight - 1.f;
        b.duck_held = c.s.desires_duck;
        b.duck_speed = c.s.duck_speed;
        b.last_duck_time = c.s.last_duck_time;
        b.time = static_cast<float>(tick) * w.dt;
        return b;
    }
    static math::vector3 to_math(const sdk::Vec3& v) { return math::vector3{v.x,v.y,v.z}; }
} // namespace

    void reset_strafe_one() { g_eb = EbState{}; }

    void run_edgebug_s1(Ctx& c) {
        auto& S = settings();
        if (!c.base || !c.envp) return;
        const int64_t tick = command_tick(c);
        const auto vel = c.s.has_tick ? c.s.tick_vel : c.s.vel;
        const auto origin = c.s.has_tick ? c.s.tick_origin : c.s.origin;

        if (g_eb.seen_tick < 0 || !same(origin, g_eb.seen_origin) || !same(vel, g_eb.seen_vel) || tick < g_eb.seen_tick) {
            g_eb.seen_origin = origin; g_eb.seen_vel = vel; g_eb.seen_tick = tick;
        }
        const int64_t behind = tick - g_eb.seen_tick;
        const bool fresh = !same(origin, g_eb.due_origin) || !same(vel, g_eb.due_vel);
        if (g_eb.judge && tick > g_eb.due && ((fresh && behind == 0) || tick > g_eb.due + 4)) {
            g_eb.judge = false;
            (void)(!c.s.on_ground && (S.edgebug_only_velocity ? vel.z > g_eb.due_vz*0.5f && vel.z > -40.f : vel.z > g_eb.due_vz));
        }
        if (!bind_active(S.edgebug, S.edgebugBind)) { g_eb.active = false; return; }
        if (!c.s.on_ground && vel.z <= 0.f) c.edgebug_owns_jump = true;
        if (c.s.on_ground || c.s.move_type == 9 || c.s.move_type == 7 || c.jumpbug_active || c.pixelsurf_active) {
            g_eb.active = false; return;
        }
        if (g_eb.active && tick > g_eb.due) g_eb.active = false;
        if (behind > 2) return;
        if (g_eb.active && behind == 0 && tick > g_eb.found_tick && tick < g_eb.due) {
            const int64_t k = tick - g_eb.found_tick - 1;
            if (k >= 0 && k < g_eb.path_n) {
                const math::vector3 d = origin - g_eb.path[k];
                if (std::sqrt(d.x*d.x + d.y*d.y + d.z*d.z) > kDriftDrop) { g_eb.active = false; g_eb.searched_tick = -1; }
            }
        }

        if (!g_eb.active && behind == 0 && g_eb.searched_tick != tick) {
            g_eb.searched_tick = tick;
            int traces = 0;
            const ebsim::Trace tr = make_trace(c, traces, kTraceBudget);
            const ebsim::World w = make_world(c);
            const ebsim::Body now = make_body(c, tick, w);
            const int radius = std::clamp(S.edgebug_ticks, 8, kMaxRadius);
            static ebsim::Body starts[2][kMaxRadius];
            static sdk::Vec3 paths[2][kMaxRadius];
            int lens[2] = {0,0};
            for (int pass = 0; pass < 2 && !g_eb.active; ++pass) {
                ebsim::Body b = now;
                ebsim::Input in; in.duck = pass == 1;
                float before = b.vel.z;
                for (int i = 0; i < radius; ++i) {
                    starts[pass][i] = b;
                    const ebsim::TickResult r = ebsim::tick(b, w, tr, in);
                    if (r.stuck || r.on_ground) break;
                    paths[pass][i] = b.origin;
                    lens[pass] = i + 1;
                    g_eb.path[i] = to_math(b.origin);
                    if (S.edgebug_only_velocity ? (in_window(b.vel.z) && before < kSlipLow) : ebsim::fall_slowed(r, b)) {
                        g_eb.active = true; g_eb.due = tick + i;
                        g_eb.duck = pass == 1; g_eb.pre_duck = g_eb.duck; g_eb.duck_tick = tick;
                        g_eb.path_n = i + 1; g_eb.found_tick = tick;
                        g_eb.lock_yaw = c.view_yaw;
                        const auto* va = proto::impl_ptr<proto::msg_qangle>(c.base->m_viewangles);
                        g_eb.lock_pitch = va ? va->m_x : 0.f;
                        break;
                    }
                    before = b.vel.z;
                }
            }
            int switch_traces = 0;
            const ebsim::Trace tr2 = make_trace(c, switch_traces, kSwitchBudget);
            const int longest = std::max(lens[0], lens[1]);
            for (int i = 1; i < longest && !g_eb.active && switch_traces <= kSwitchBudget; ++i) {
                for (int pass = 0; pass < 2 && !g_eb.active; ++pass) {
                    if (i >= lens[pass]) continue;
                    ebsim::Body b = starts[pass][i];
                    const float reach = std::fabs(b.vel.z)*w.dt*kSwitchLook + w.gravity*w.dt*w.dt*kSwitchLook*kSwitchLook + 12.f;
                    TraceOut under;
                    const sdk::Vec3 to{b.origin.x + b.vel.x*w.dt*kSwitchLook, b.origin.y + b.vel.y*w.dt*kSwitchLook, b.origin.z - reach};
                    if (!tr2(b.origin, to, b.mins, b.maxs, under) || under.fraction >= 1.f) continue;
                    ebsim::Input in; in.duck = pass != 1;
                    float before = b.vel.z;
                    for (int j = 0; j < kSwitchLook && i+j < kMaxRadius; ++j) {
                        const ebsim::TickResult r = ebsim::tick(b, w, tr2, in);
                        if (r.stuck || r.on_ground) break;
                        if (S.edgebug_only_velocity ? (in_window(b.vel.z) && before < kSlipLow) : ebsim::fall_slowed(r, b)) {
                            g_eb.active = true; g_eb.due = tick + i + j;
                            g_eb.pre_duck = pass == 1; g_eb.duck = pass != 1; g_eb.duck_tick = tick + i;
                            for (int k = 0; k < i; ++k) g_eb.path[k] = to_math(paths[pass][k]);
                            g_eb.path[i+j] = to_math(b.origin);
                            g_eb.path_n = i+j+1; g_eb.found_tick = tick;
                            g_eb.lock_yaw = c.view_yaw;
                            const auto* va = proto::impl_ptr<proto::msg_qangle>(c.base->m_viewangles);
                            g_eb.lock_pitch = va ? va->m_x : 0.f;
                            break;
                        }
                        if (i+j < kMaxRadius) g_eb.path[i+j] = to_math(b.origin);
                        before = b.vel.z;
                    }
                }
            }
        }
        if (!g_eb.active) return;

        // Hold the plan's crouch, keys up, no jump/strafer.
        if (c.base->subtick_moves_size() > 0) subtick_replace(c.base, nullptr, 0);
        const bool want_duck = tick >= g_eb.duck_tick ? g_eb.duck : g_eb.pre_duck;
        if (want_duck != ((c.cmd->buttons.value & Btn::in_duck) != 0))
            subtick_add_button(c.base, Btn::in_duck, want_duck, 0.f);
        set_button(c, Btn::in_duck, want_duck);
        set_move(c, 0.f, 0.f);
        set_move_keys(c, 0.f, 0.f);
        c.edgebug_active = true;
        c.edgebug_owns_jump = true;
        if (S.edgebug_lock_camera) {
            subtick_strip_yaw(c.base);
            auto* ov = c.base->mutable_viewangles();
            if (ov) { ov->set_x(g_eb.lock_pitch); ov->set_y(g_eb.lock_yaw); }
            c.view_written = true;
        }
        if (tick == g_eb.due && !g_eb.judge) {
            g_eb.judge = true; g_eb.due_vz = vel.z; g_eb.due_origin = origin; g_eb.due_vel = vel;
        }
    }

} // namespace Doli
