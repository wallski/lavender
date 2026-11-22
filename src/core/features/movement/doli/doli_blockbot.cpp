#include "pch.h"
#include "doli_features.h"
#include "imgui.h"
#include "core/features/combat/CombatShared.h"
#include "config/OffsetConfig.h"
#include "../../../math/hash.hpp"
#include <algorithm>
#include <cmath>

// Blockbot — exact port of features/blockbot.cpp (blockbot.lua). Nearest
// teammate within 800u (kept within 1000u); stand on their head, view-angle
// strafe to keep them on the line, or front-block 35u in front of them.
namespace Doli {
namespace {

    constexpr float kMaxPlayerSpeed = 250.f, kDt = 1.f/64.f;
    constexpr float kAutojumpVz = 200.f, kMaxCorrection = 100.f;
    constexpr int kOnHeadFrames = 10;
    constexpr float kOnHeadDeadzone = 1.f, kOnHeadHeight = 72.f, kOnHeadZ = 5.f, kOnHeadXY = 15.f;
    constexpr float kFrontDistance = 35.f, kFrontDeadzone = 5.f;
    constexpr int kFrontFrames = 4;
    constexpr float kFrontTimescale = 0.15f, kFrontGain = 35.f, kFrontDirSpeed = 50.f;
    constexpr float kStrafePower = 1.f, kPredMin = 1.f, kPredMax = 4.f, kPredAdad = 1.f;
    constexpr float kAccelDamping = 0.85f, kDeadzoneBase = 0.2f, kDeadzoneAdad = 0.05f;
    constexpr float kAdadMinSpeed = 70.f, kAdadDuration = 0.3f, kAdadMinOffset = 0.1f, kAdadWindow = 0.15f;
    constexpr int kAdadMinCount = 2;
    constexpr float kFindRange = 800.f, kKeepRange = 1000.f;

    template <class T> static T bb_read(uintptr_t a, T fb = T{}) {
        if (a < 0x10000) return fb;
        __try { return *reinterpret_cast<T*>(a); }
        __except (EXCEPTION_EXECUTE_HANDLER) { return fb; }
    }
    static float norm_yaw(float a) { while (a > 180.f) a -= 360.f; while (a < -180.f) a += 360.f; return a; }

    struct State {
        uintptr_t target = 0, accel_ref = 0;
        bool have_prev = false;
        math::vector3 prev_vel{};
        float prev_dt = kDt;
        int prev_sign = 0;
        float adad_timer = 0.f, last_change = 0.f;
        int streak = 0;
        // What the overlay draws (source's BlockbotView).
        math::vector3 view_target{}, view_local{};
        bool view_on_head = false;
        ULONGLONG view_at = 0;
    };
    static State g_bb;

    struct Mate { uintptr_t pawn = 0, controller = 0; math::vector3 origin{}, vel{}; };

    static bool alive_at(uintptr_t pawn, math::vector3& origin) {
        if (!pawn || bb_read<int>(pawn + SCHEMA("C_BaseEntity", "m_iHealth"_hash), 0) <= 0) return false;
        const uintptr_t node = bb_read<uintptr_t>(pawn + SCHEMA("C_BaseEntity", "m_pGameSceneNode"_hash));
        if (node < 0x10000 || bb_read<uint8_t>(node + SCHEMA("CGameSceneNode", "m_bDormant"_hash)) != 0) return false;
        origin = bb_read<math::vector3>(node + SCHEMA("CGameSceneNode", "m_vecAbsOrigin"_hash));
        return std::isfinite(origin.x) && std::isfinite(origin.y) && std::isfinite(origin.z);
    }

    static bool find_mate(const math::vector3& me, Mate& out) {
        const uintptr_t localPawn = CombatShared::GetLocalPawn();
        const uintptr_t localCtrl = CombatShared::GetLocalController();
        if (!localPawn || !localCtrl) return false;
        const int team = bb_read<uint8_t>(localPawn + SCHEMA("C_BaseEntity", "m_iTeamNum"_hash), 0);
        uintptr_t best_pawn = 0, best_ctrl = 0, held_ctrl = 0;
        float best = kFindRange;
        math::vector3 best_origin{}, held_origin{};
        bool held_ok = false;
        for (int i = 1; i <= 64; ++i) {
            const uintptr_t ctrl = CombatShared::GetEntityByIndex(i);
            if (!ctrl || ctrl == localCtrl || !bb_read<uint8_t>(ctrl + SCHEMA("CCSPlayerController", "m_bPawnIsAlive"_hash))) continue;
            const uint32_t handle = bb_read<uint32_t>(ctrl + SCHEMA("CBasePlayerController", "m_hPawn"_hash));
            const uintptr_t pawn = CombatShared::GetEntityByHandle(handle);
            if (!pawn || pawn == localPawn || bb_read<uint8_t>(pawn + SCHEMA("C_BaseEntity", "m_iTeamNum"_hash), 0) != team) continue;
            math::vector3 o;
            if (!alive_at(pawn, o)) continue;
            const float d = std::sqrt((o.x-me.x)*(o.x-me.x) + (o.y-me.y)*(o.y-me.y) + (o.z-me.z)*(o.z-me.z));
            if (pawn == g_bb.target && d < kKeepRange) { held_ok = true; held_ctrl = ctrl; held_origin = o; }
            if (d > 1.f && d < best) { best = d; best_pawn = pawn; best_ctrl = ctrl; best_origin = o; }
        }
        if (held_ok) { out.pawn = g_bb.target; out.controller = held_ctrl; out.origin = held_origin; }
        else {
            g_bb.target = best_pawn;
            if (!best_pawn) { g_bb.prev_sign = 0; g_bb.adad_timer = 0.f; g_bb.last_change = 0.f; g_bb.streak = 0; return false; }
            out.pawn = best_pawn; out.controller = best_ctrl; out.origin = best_origin;
        }
        out.vel = bb_read<math::vector3>(out.pawn + SCHEMA("C_BaseEntity", "m_vecAbsVelocity"_hash));
        if (!std::isfinite(out.vel.x) || !std::isfinite(out.vel.y) || !std::isfinite(out.vel.z)) out.vel = {};
        return true;
    }

    static void move_towards(const math::vector3& n, float scale, float yaw_deg, float& forward, float& left) {
        const float y = yaw_deg * 3.14159265358979323846f/180.f, cy = std::cos(y), sy = std::sin(y);
        forward = std::clamp((n.x*cy + n.y*sy) * scale, -1.f, 1.f);
        left = std::clamp((-n.x*sy + n.y*cy) * scale, -1.f, 1.f);
    }

} // namespace

    void reset_blockbot() { g_bb = State{}; }

    void run_blockbot(Ctx& c) {
        Settings& S = settings();
        if (!bind_active(S.blockbot, S.blockbotBind) || !c.base) { reset_blockbot(); return; }
        const math::vector3 me = c.s.origin;
        Mate mate;
        if (!find_mate(me, mate)) { g_bb.accel_ref = 0; g_bb.have_prev = false; return; }

        const uintptr_t localCtrl = CombatShared::GetLocalController();
        const float ping = std::clamp(bb_read<int>(localCtrl + SCHEMA("CCSPlayerController", "m_iPing"_hash), 0), 0, 1000) / 1000.f;
        const float mate_ping = std::clamp(bb_read<int>(mate.controller + SCHEMA("CCSPlayerController", "m_iPing"_hash), 0), 0, 1000) / 1000.f;
        const math::vector3 tp = mate.origin, tv = mate.vel;
        const float tspeed = std::sqrt(tv.x*tv.x + tv.y*tv.y);

        float ax = 0.f, ay = 0.f;
        if (g_bb.accel_ref != mate.pawn || !g_bb.have_prev) { g_bb.accel_ref = mate.pawn; g_bb.have_prev = true; }
        else if (g_bb.prev_dt > 0.001f) {
            ax = (tv.x - g_bb.prev_vel.x) / g_bb.prev_dt * kAccelDamping;
            ay = (tv.y - g_bb.prev_vel.y) / g_bb.prev_dt * kAccelDamping;
        }
        g_bb.prev_vel = tv; g_bb.prev_dt = kDt;

        const bool on_head = (me.z - tp.z) > kOnHeadZ && std::fabs(me.x - tp.x) <= kOnHeadXY && std::fabs(me.y - tp.y) <= kOnHeadXY;
        // Publish the view for the overlay (the target's feet a few ticks ahead).
        {
            const float t = kDt * (on_head ? kOnHeadFrames : (S.blockbot_mode == 1 ? kFrontFrames : 4)) + ping + mate_ping;
            g_bb.view_target = { tp.x + tv.x*t, tp.y + tv.y*t, tp.z + tv.z*t };
            g_bb.view_local = me;
            g_bb.view_on_head = on_head;
            g_bb.view_at = GetTickCount64();
        }
        if (S.blockbot_autojump && !on_head && std::fabs(tv.z) > kAutojumpVz && c.s.on_ground)
            set_button(c, Btn::in_jump, true);

        if (g_bb.adad_timer > 0.f) g_bb.adad_timer = std::max(0.f, g_bb.adad_timer - kDt);
        bool adad = g_bb.adad_timer > 0.f;

        const float yaw = c.view_yaw;
        float forward = c.base->forwardmove() * c.fwd_sign, left = c.base->leftmove() * c.left_sign;
        if (on_head) {
            const float t = kDt * kOnHeadFrames + ping + mate_ping;
            const math::vector3 aim{tp.x + tv.x*t, tp.y + tv.y*t, tp.z + tv.z*t + kOnHeadHeight};
            const math::vector3 need{aim.x - me.x, aim.y - me.y, 0.f};
            const float dist = std::sqrt(need.x*need.x + need.y*need.y);
            forward = left = 0.f;
            if (dist > kOnHeadDeadzone) {
                const float corr = std::min(dist / kMaxCorrection, 1.f);
                const float desired = std::min(tspeed + kMaxPlayerSpeed*corr, kMaxPlayerSpeed);
                move_towards(need * (1.f/dist), desired / kMaxPlayerSpeed, yaw, forward, left);
            }
        } else if (S.blockbot_mode == 0) {
            left = 0.f;
            const float speed_factor = std::clamp(tspeed / kMaxPlayerSpeed, 0.f, 1.f);
            const float frames = adad ? kPredAdad : kPredMin + (kPredMax - kPredMin)*speed_factor;
            const float t = kDt * frames + ping + mate_ping;
            const float px = tp.x + tv.x*t + 0.5f*ax*t*t, py = tp.y + tv.y*t + 0.5f*ay*t*t;
            const float y = yaw * 3.14159265358979323846f/180.f;
            const float lateral = (px - me.x)*std::sin(y) + (py - me.y)*-std::cos(y);
            const int sign = std::fabs(lateral) > kAdadMinOffset ? (lateral > 0.f ? 1 : -1) : 0;
            const float now = static_cast<float>(command_tick(c)) * kDt;
            if (tspeed > kAdadMinSpeed && sign != 0 && g_bb.prev_sign != 0 && sign != g_bb.prev_sign) {
                const float since = now - g_bb.last_change;
                g_bb.streak = (since > 0.f && since <= kAdadWindow) ? g_bb.streak + 1 : 1;
                g_bb.last_change = now;
                if (g_bb.streak >= kAdadMinCount) { g_bb.adad_timer = kAdadDuration; adad = true; }
            } else { g_bb.streak = 0; g_bb.last_change = now; }
            g_bb.prev_sign = sign;
            const float deadzone = adad ? kDeadzoneAdad : kDeadzoneBase;
            if (std::fabs(lateral) > deadzone) left = lateral > 0.f ? -kStrafePower : kStrafePower;
        } else {
            g_bb.prev_sign = 0; g_bb.adad_timer = 0.f; g_bb.last_change = 0.f; g_bb.streak = 0;
            const float t = kDt * kFrontFrames + ping + mate_ping;
            const math::vector3 pred{tp.x + tv.x*t, tp.y + tv.y*t, tp.z};
            float dir = 0.f;
            if (tspeed > kFrontDirSpeed && (tv.x != 0.f || tv.y != 0.f))
                dir = std::atan2(tv.y, tv.x) * 180.f/3.14159265358979323846f;
            else
                dir = bb_read<float>(mate.pawn + SCHEMA("C_CSPlayerPawn", "m_angEyeAngles"_hash) + 4, 0.f);
            if (!std::isfinite(dir)) dir = 0.f;
            const float dr = dir * 3.14159265358979323846f/180.f;
            const math::vector3 block{pred.x + std::cos(dr)*kFrontDistance, pred.y + std::sin(dr)*kFrontDistance, pred.z};
            const math::vector3 need{block.x - me.x, block.y - me.y, 0.f};
            const float dist = std::sqrt(need.x*need.x + need.y*need.y);
            forward = left = 0.f;
            if (dist > kFrontDeadzone) {
                const float corr_t = std::max(1e-5f, kDt * std::max(0.001f, kFrontTimescale));
                const float desired = std::min(tspeed + (dist / corr_t)*kFrontGain, kMaxPlayerSpeed);
                move_towards(need * (1.f/dist), desired / kMaxPlayerSpeed, yaw, forward, left);
            }
        }
        set_move(c, forward, left);
        set_move_keys(c, forward, left);
    }

    bool blockbot_view(BlockbotView& out) {
        if (!g_bb.target || GetTickCount64() - g_bb.view_at > 150) return false;
        out.target = g_bb.view_target;
        out.local = g_bb.view_local;
        out.on_head = g_bb.view_on_head;
        return true;
    }

    void blockbotRender() {
        if (!settings().blockbot_draw) return;
        if (!ImGui::GetDrawListSharedData()) return;
        BlockbotView v;
        if (!blockbot_view(v)) return;
        ImDrawList* dl = ImGui::GetBackgroundDrawList();
        if (!dl) return;
        const ImU32 col = v.on_head
            ? IM_COL32(settings().blockbot_head_color[0], settings().blockbot_head_color[1], settings().blockbot_head_color[2], settings().blockbot_head_color[3])
            : IM_COL32(settings().blockbot_color[0], settings().blockbot_color[1], settings().blockbot_color[2], settings().blockbot_color[3]);
        const ImVec2 screen = ImGui::GetIO().DisplaySize;

        Vec3 t{ v.target.x, v.target.y, v.target.z };
        Vec3 s{};
        if (CombatShared::WorldToScreen(t, s) && s.x > -50 && s.y > -50 && s.x < screen.x + 50 && s.y < screen.y + 50) {
            const float radius = v.on_head ? 25.f : 20.f;
            dl->AddCircleFilled(ImVec2(s.x, s.y), radius, IM_COL32((col>>16)&0xFF, (col>>8)&0xFF, col&0xFF, v.on_head ? 100 : 60), 24);
            dl->AddCircle(ImVec2(s.x, s.y), radius, col, 24, 2.f);
        }
        Vec3 l{ v.local.x, v.local.y, v.local.z };
        Vec3 ls{};
        if (CombatShared::WorldToScreen(l, ls) && CombatShared::WorldToScreen(t, s))
            dl->AddLine(ImVec2(ls.x, ls.y), ImVec2(s.x, s.y), col, 1.5f);
    }

} // namespace Doli
