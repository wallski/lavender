#include "pch.h"
#include "doli_features.h"
#include "doli_feedback.h"
#include "doli_indicators.h"
#include "../../../diagnostics/Log.h"
#include <cmath>

// Pixel surf — second method (the user's source as given): four 1-unit hull
// sweeps from the drawn origin, closest wall gives yaw along it + the slip
// turn and side key. No FOV/hold/assist/accel. Port of
// features/pixelsurf.cpp: run_pixelsurf_second_with.
namespace Doli {
namespace {
    constexpr float kScanStep = 1.f, kMaxNormalZ = 0.7f, kPlayerRadius = 24.f;
    constexpr float kGroundTrace = 2048.f, kGroundOffset = 8.f, kRetryOffset = 32.f;
    constexpr float kSlipLow = -8.293333f, kSlipHigh = -5.628950f, kRearmSpeed = 20.f;
    constexpr float kPi = 3.14159265358979323846f;
    static float norm_yaw(float a) { while (a > 180.f) a -= 360.f; while (a < -180.f) a += 360.f; return a; }
    static float turn_angle(float speed, bool slipping) {
        if (speed < 60.f) return 10.f;
        return std::asin(std::clamp((slipping ? 30.006001f : 29.933001f)/speed, -1.f, 1.f)) * (180.f/kPi);
    }
    struct Candidate {
        float target_yaw = 0.f, distance = 1e30f;
        bool surface_side = false, found = false;
        math::vector3 normal{};
    };
    struct Second { int64_t tick = -1; int surf_ticks = 0; bool notified = false; float last_z = 0.f; };
    static Second g_second;
}
    void reset_pixelsurf2() { g_second = Second{}; }

    void run_pixelsurf_second(Ctx& c) {
        if (!bind_active(settings().pixelsurf, settings().pixelsurfBind) || !c.base || !c.envp) { reset_pixelsurf2(); return; }
        if (c.s.on_ground) { reset_pixelsurf2(); return; }
        const auto* va = proto::impl_ptr<proto::msg_qangle>(c.base->m_viewangles);
        if (!va) return;

        const math::vector3 origin = c.s.origin, vel = c.s.vel;
        const float speed = std::sqrt(vel.x*vel.x + vel.y*vel.y);
        const float pitch = va->m_x;
        const float yaw = norm_yaw(c.view_yaw);
        const bool slipping = vel.z >= kSlipLow && vel.z <= kSlipHigh;
        const float turn = turn_angle(speed, slipping);
        const float view_rad = yaw * kPi/180.f;
        const bool reversed = speed >= 5.f && std::fabs(norm_yaw(std::atan2(vel.y, vel.x)*(180.f/kPi) - yaw)) > 90.f;

        const auto scan = [&](const math::vector3& at, Candidate& best) {
            const float dirs[4][2] = {{1.f,0.f},{0.f,1.f},{-1.f,0.f},{0.f,-1.f}};
            best = Candidate{};
            for (const auto& d : dirs) {
                const math::vector3 end{at.x + d[0]*kScanStep, at.y + d[1]*kScanStep, at.z};
                TraceOut t;
                if (!trace_hull(c.s.pawn, c.s.ms, at, end, c.s.mins, c.s.maxs, t)) continue;
                if (t.fraction >= 1.f || t.all_solid || std::fabs(math::vector3{t.normal.x,t.normal.y,t.normal.z}.z) >= kMaxNormalZ) continue;
                const math::vector3 nrm{t.normal.x,t.normal.y,t.normal.z};
                const float normal_yaw = norm_yaw(std::atan2(nrm.y, nrm.x)*(180.f/kPi));
                const float normal_rad = normal_yaw*kPi/180.f;
                const bool side = std::sin(normal_rad)*std::cos(view_rad) - std::cos(normal_rad)*std::sin(view_rad) > 0.f;
                const float parallel = norm_yaw(normal_yaw + (side ? -90.f : 90.f));
                const bool add_turn = slipping ^ reversed ^ side;
                const float target = norm_yaw(parallel + (add_turn ? turn : -turn));
                const float dx = t.end_pos.x - at.x, dy = t.end_pos.y - at.y;
                const float distance = std::sqrt(dx*dx + dy*dy) - kPlayerRadius;
                if (distance >= best.distance) continue;
                best.target_yaw = target; best.distance = distance;
                best.surface_side = side; best.found = true; best.normal = nrm;
            }
        };

        Candidate best;
        scan(origin, best);
        if (!best.found) {
            const math::vector3 ground_end{origin.x, origin.y, origin.z - kGroundTrace};
            TraceOut g;
            if (trace_hull(c.s.pawn, c.s.ms, origin, ground_end, {}, {}, g) && g.fraction < 1.f && !g.all_solid) {
                const float gd = origin.z - g.end_pos.z;
                scan({origin.x - kRetryOffset, origin.y - kRetryOffset, origin.z - kRetryOffset}, best);
                if (!best.found) scan({origin.x, origin.y, origin.z - gd + kGroundOffset}, best);
            }
        }

        const int64_t tick = command_tick(c);
        const bool fresh = tick <= 0 || tick != g_second.tick;
        if (fresh) g_second.tick = tick;
        if (!best.found) {
            if (fresh) {
                g_second.surf_ticks = 0;
                if (vel.z <= -kRearmSpeed) g_second.notified = false;
                g_second.last_z = vel.z;
            }
            return;
        }
        if (fresh) {
            ++g_second.surf_ticks;
            const bool level = std::fabs(vel.z) <= 0.5f;
            const bool from_fall = g_second.last_z <= -7.f;
            if (!g_second.notified && (from_fall || level || g_second.surf_ticks >= 2)) {
                g_second.notified = true;
                Doli::Feedback::onPixelSurfHit(speed);
                Doli::Indicators::fire("PX");
            }
            g_second.last_z = vel.z;
        }

        auto* ov = c.base->mutable_viewangles();
        if (ov) { ov->set_x(pitch); ov->set_y(best.target_yaw); }
        c.view_written = true;
        c.pixelsurf_active = true;
        if (settings().pixelsurf_silent) keepCamera(best.target_yaw);
        {
            static int logged = 0;
            static std::int64_t lastTick = -1000;
            const std::int64_t tick = command_tick(c);
            if (logged < 400 && tick - lastTick > 16) {
                logged++; lastTick = tick;
                Log("[doli ps2] tick %lld: ACTIVE yaw %.1f -> %.1f, side=%s, slip=%s, silent=%s\n",
                    (long long)tick, yaw, best.target_yaw, (best.surface_side ^ slipping) ? "right" : "left",
                    slipping ? "yes" : "no", settings().pixelsurf_silent ? "yes" : "no");
            }
        }
        const bool move_right = best.surface_side ^ slipping;
        const float left = move_right ? -1.f : 1.f;
        set_move(c, 0.f, left);
        set_move_keys(c, 0.f, left);
    }
} // namespace Doli
