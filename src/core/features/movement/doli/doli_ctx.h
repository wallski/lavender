#pragma once
// Engine glue for the exact Doliprane movement port. Maps their sdk::BaseCmd /
// PawnState / Ctx to Nova's proto + schema + tracing systems.
#include "pch.h"
#include "core/memory/Proto.h"
#include "core/features/combat/legit/triggerbot/UsercmdLayout.h"
#include "core/systems/systems.hpp"
#include "core/systems/cstypes.hpp"
#include "core/systems/Tracing.h"
#include "core/systems/schemas/Schemas.h"
#include "core/features/combat/CombatShared.h"
#include "render/Renderer.h"
#include "config/OffsetConfig.h"
#include "../../../math/math.hpp"
#include "../../../math/hash.hpp"
#include <cstdint>
#include <cstddef>
#include <functional>
#include <vector>
#include <optional>

// Minimal sdk shim shared by the verbatim simulator headers.
namespace sdk {
    constexpr float kPi = 3.14159265358979323846f;
    constexpr float kRad2Deg = 180.0f / kPi;
    constexpr float kDeg2Rad = kPi / 180.0f;
    constexpr float kTickInterval = 1.0f / 64.0f;
    inline float clampf(float v, float lo, float hi) { return std::min(std::max(v, lo), hi); }
    inline float normalize_yaw(float a) { while (a > 180.f) a -= 360.f; while (a < -180.f) a += 360.f; return a; }
    struct Vec3 {
        float x = 0.f, y = 0.f, z = 0.f;
        Vec3() = default;
        Vec3(float a, float b, float c) : x(a), y(b), z(c) {}
        Vec3 operator+(const Vec3& o) const { return {x+o.x, y+o.y, z+o.z}; }
        Vec3 operator-(const Vec3& o) const { return {x-o.x, y-o.y, z-o.z}; }
        Vec3 operator*(float s) const { return {x*s, y*s, z*s}; }
        float dot(const Vec3& o) const { return x*o.x + y*o.y + z*o.z; }
        float length() const { return std::sqrt(x*x + y*y + z*z); }
        float length2d() const { return std::sqrt(x*x + y*y); }
        bool finite() const { return std::isfinite(x) && std::isfinite(y) && std::isfinite(z); }
    };
}

namespace Doli {

    namespace Btn = cstypes::command_buttons;
    constexpr float kTickInterval = 1.0f / 64.0f;

    // ---- Pawn state (mirrors feat::PawnState) ---------------------------------------------------------------
    struct PawnState {
        uintptr_t pawn = 0, ms = 0;
        int health = 0;
        uint8_t life = 1;
        uint32_t flags = 0;
        bool on_ground = false;
        uint8_t move_type = 0;
        float water_level = 0.f;
        math::vector3 vel{}, origin{};       // drawn (abs) values
        math::vector3 tick_vel{}, tick_origin{}; // networked, cell-unquantized
        bool has_tick = false;
        math::vector3 mins{}, maxs{};
        float speed2d = 0.f;
        float duck_amount = 0.f, duck_speed = 0.f, last_duck_time = 0.f;
        bool ducked = false, ducking = false, desires_duck = false;
        int last_jump_tick = -1;
        int landed_tick = -1;
        float landed_frac = 0.f;
        int jump_press_tick = -1;
        float jump_press_frac = 0.f;
        float max_speed = 250.f, surface_friction = 1.f, gravity_scale = 1.f;
        float fall_velocity = 0.f, last_cmd_fwd = 0.f, last_cmd_left = 0.f;
        bool valid = false;
    };

    // ---- Environment (CVars) -------------------------------------------------------------------------------
    struct Env {
        float gravity = 800.f, accelerate = 5.5f, friction = 5.2f, stop_speed = 80.f;
        float standable_normal = 0.7f, step_size = 18.f;
        float jump_spam_penalty = 0.015625f, time_between_ducks = 0.4f;
        float air_accelerate = 12.f, air_max_wishspeed = 30.f;
    };
    const Env& env();

    // ---- Read the pawn state -------------------------------------------------------------------------------
    bool read_pawn_state(uintptr_t pawn, PawnState& s);
    bool movement_supported(const PawnState& s);

    // ---- Context (mirrors feat::Ctx) -----------------------------------------------------------------------
    struct Ctx {
        UsercmdLayout* cmd = nullptr;
        proto::base_usercmd_pb* base = nullptr;
        PawnState s;
        const Env* envp = nullptr;

        uint64_t user_buttons = 0;
        float user_fwd = 0.f, user_left = 0.f;
        float view_yaw = 0.f;

        int64_t tick = -1;
        int ticks_on_ground = 0, ticks_in_air = 0;

        float fwd_sign = 1.f, left_sign = 1.f;

        bool jump_this_tick = false, bhop_active = false, jumpbug_active = false;
        bool edgebug_active = false, edgebug_owns_jump = false;
        bool pixelsurf_active = false, view_written = false;

        bool holding(uint64_t bit) const { return (user_buttons & bit) != 0; }
    };

    // ---- Tiny helpers --------------------------------------------------------------------------------------
    template <typename T> static T rd(uintptr_t addr, T fallback = T{}) {
        if (addr < 0x10000) return fallback;
        __try { return *reinterpret_cast<T*>(addr); }
        __except (EXCEPTION_EXECUTE_HANDLER) { return fallback; }
    }
    static const char* sv(const char* name) { return name; } // placeholder for CVar name use if needed

    int64_t command_tick(const Ctx& c);
    void set_button(Ctx& c, uint64_t bit, bool on);
    void set_move(Ctx& c, float forward, float left);
    void set_move_keys(Ctx& c, float forward, float left);
    void wish_for_heading(const Ctx& c, float heading_deg, float magnitude, float& forward, float& left);

    // ---- Trace (mirrors game::trace_hull / BhopTrace) -------------------------------------------------------
    struct TraceOut {
        float fraction = 1.0f;
        sdk::Vec3 normal{}, position{}, end_pos{};
        bool all_solid = false, start_solid = false;
    };
    using HullTrace = std::function<bool(const math::vector3& from, const math::vector3& to,
        const math::vector3& mins, const math::vector3& maxs, TraceOut& out)>;
    bool trace_hull(uintptr_t pawn, uintptr_t ms, const math::vector3& from, const math::vector3& to,
                    const math::vector3& mins, const math::vector3& maxs, TraceOut& out);

    // ---- Subtick steps (mirrors sdk::subtick_*) ------------------------------------------------------------
    // A snapshot of one existing subtick step (raw values; when in 0..1).
    struct StepSnap {
        float when = 0.f;
        uint64_t button = 0;
        bool pressed = false, has_button = false, has_pressed = false;
        float fwd = 0.f, left = 0.f, yaw = 0.f, pitch = 0.f;
        bool has_fwd = false, has_left = false, has_yaw = false, has_pitch = false;
    };
    // One entry of a rewritten step list, same meaning as Doliprane's StepSpec.
    struct StepSpec {
        int source = -1;   // >=0: keep existing step at that index (only move it); <0: new button step
        float when = 0.f;
        uint64_t button = 0;
        bool pressed = false;
    };

    std::vector<StepSnap> subtick_snapshot(proto::base_usercmd_pb* base);
    bool subtick_replace(proto::base_usercmd_pb* base, const StepSpec* specs, size_t count);
    bool subtick_add_button(proto::base_usercmd_pb* base, uint64_t button, bool pressed, float when);
    bool subtick_add_analog(proto::base_usercmd_pb* base, float when, float d_forward, float d_left);
    bool subtick_append_turns(proto::base_usercmd_pb* base, const float* when, const float* yaw, size_t count, const float* pitch = nullptr);
    void subtick_strip_analog(proto::base_usercmd_pb* base);
    void subtick_strip_yaw(proto::base_usercmd_pb* base);
    void subtick_strip_pitch(proto::base_usercmd_pb* base);
    void subtick_sort(proto::base_usercmd_pb* base);
    void override_move(proto::base_usercmd_pb* base, float forward, float left, float last_fwd, float last_left);

} // namespace Doli
