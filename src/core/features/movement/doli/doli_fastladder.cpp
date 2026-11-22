#include "pch.h"
#include "doli_features.h"
#include "../../../math/hash.hpp"
#include <cmath>

// Fast ladder — exact port of Doliprane's features/fastladder.cpp (botox's).
// Forward/back + a side key pushed to full, command turned so the two push
// square into the ladder face (normal m_vecLadderNormal); up/down from the
// player's own keys. Only the command turns (the camera is restored by the
// input hook's keep_camera).
namespace Doli {
namespace {
    static float norm_yaw(float a) { while (a > 180.f) a -= 360.f; while (a < -180.f) a += 360.f; return a; }
}
    void run_fastladder(Ctx& c) {
        auto& S = settings();
        if (!bind_active(S.fastladder, S.fastladderBind) || !c.base || c.s.move_type != 9) return; // 9 = ladder

        const uint64_t buttons = c.cmd->buttons.value;
        float f = 0.f, l = 0.f;
        if (buttons & Btn::in_forward) f += 1.f;
        if (buttons & Btn::in_back) f -= 1.f;
        if (buttons & Btn::in_moveleft) l += 1.f;
        if (buttons & Btn::in_moveright) l -= 1.f;
        if (f == 0.f) {
            const float raw = c.base->forwardmove() * c.fwd_sign;
            f = raw > 0.5f ? 1.f : (raw < -0.5f ? -1.f : 0.f);
        }
        if (l == 0.f) {
            const float raw = c.base->leftmove() * c.left_sign;
            l = raw > 0.5f ? 1.f : (raw < -0.5f ? -1.f : 0.f);
        }
        if (f == 0.f) return;

        const auto* va = proto::impl_ptr<proto::msg_qangle>(c.base->m_viewangles);
        if (!va) return;
        const float cam_yaw = va->m_y, cam_pitch = va->m_x;

        float into = cam_yaw;
        // ladder normal lives on the movement services: m_vecLadderNormal
        const auto ladderOff = SCHEMA("CCSPlayer_MovementServices", "m_vecLadderNormal"_hash);
        const math::vector3 ln = ladderOff ? rd<math::vector3>(c.s.ms + ladderOff, {}) : math::vector3{};
        const float nh = std::sqrt(ln.x*ln.x + ln.y*ln.y);
        if (std::isfinite(nh) && nh > 0.5f) into = std::atan2(-ln.y, -ln.x) * (180.f/3.14159265358979323846f);

        const float cy = std::cos(cam_yaw*3.14159265358979323846f/180.f), sy = std::sin(cam_yaw*3.14159265358979323846f/180.f);
        const float cp = std::cos(cam_pitch*3.14159265358979323846f/180.f), sp = std::sin(cam_pitch*3.14159265358979323846f/180.f);
        const float ix = std::cos(into*3.14159265358979323846f/180.f), iy = std::sin(into*3.14159265358979323846f/180.f);
        const float vx = f*cp*cy - l*sy, vy = f*cp*sy + l*cy, vz = -f*sp;
        const float climb = vz + vx*ix + vy*iy;
        if (std::fabs(climb) < 0.05f) return;
        const bool up = climb > 0.f;
        const float target = up ? into : into + 180.f;

        const auto yaw_for = [&](float side) { return norm_yaw(target - std::atan2(side, f) * 180.f/3.14159265358979323846f); };
        if (l == 0.f) {
            const float right = yaw_for(-1.f), left = yaw_for(1.f);
            l = std::fabs(norm_yaw(right - cam_yaw)) <= std::fabs(norm_yaw(left - cam_yaw)) ? -1.f : 1.f;
        }
        const float yaw = yaw_for(l);

        set_move(c, f, l);
        set_move_keys(c, f, l);
        subtick_strip_yaw(c.base);
        subtick_strip_pitch(c.base);
        auto* ov = c.base->mutable_viewangles();
        if (ov) { ov->set_x(0.f); ov->set_y(yaw); }
        c.view_written = true;
    }

    // Pixel surf: second method from the source (run_pixelsurf_second_with) —
    // four axis sweeps, ground-retry scan, slip-band detection, whole-tick yaw
    // and side key. Kept here separately so pixelsurf_method selects it.
}

// namespace
