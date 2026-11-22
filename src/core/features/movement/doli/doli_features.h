#pragma once
#include "doli_ctx.h"
#include <vector>

namespace Doli {

    // Bind: key (VK code, 0 = unbound) + mode (0 Always, 1 Hold, 2 Toggle).
    struct Bind {
        int key = 0;
        int mode = 0;
        bool toggled = false; // runtime toggle state (not persisted)
    };
    // True when a feature's bind is currently satisfied.
    bool bind_active(bool enabled, Bind& b);

    // Reset per-feature state (new map / disconnect / respawn).
    void reset_all();

    // Pipeline entry: build Ctx and run every movement feature in the source's order.
    void on_create_move(UsercmdLayout* cmd, proto::base_usercmd_pb* base);

    // When a feature turns the command yaw but the camera should stay put (silent pixel surf),
    // snapshot the camera here and restore it from the render loop (the game copies command yaw
    // to the camera in ValidateInput). Guarded so it never fights aimbot/anti-aim camera writes.
    void keepCamera(float writtenYaw);
    void restoreCameraIfKept();

    // Individual features (used by the pipeline; exposed for tests).
    void run_bhop(Ctx& c);
    void run_autostrafe(Ctx& c);
    void run_jumpbug(Ctx& c);
    void run_edgejump(Ctx& c);
    void run_quickstop(Ctx& c);
    void run_moonwalk(Ctx& c);
    void run_pixelsurf(Ctx& c);
    void run_edgebug(Ctx& c);
    void reset_edgebug();
    // World-space path overlay of the last planned edge bug (source's "Draw path").
    void edgebugPathRender();
    void run_jump_styles(Ctx& c);
    void run_blockbot(Ctx& c);
    void reset_blockbot();
    // Blockbot overlay (source's esp_draw.cpp draw_blockbot).
    struct BlockbotView { math::vector3 target{}, local{}; bool on_head = false; };
    bool blockbot_view(BlockbotView& out);
    void blockbotRender();
    void run_fastladder(Ctx& c);
    void run_pixelsurf_second(Ctx& c);
    void reset_pixelsurf2();
    void run_edgebug_s1(Ctx& c);
    void reset_strafe_one();

    // Settings (mirrors cfg.hpp — every movement option from Doliprane).
    struct Settings {
        bool master = false;   // source's movement master switch
        bool bhop = false;
        bool autostrafe = false;
        bool edgejump = false;
        bool edgejump_safety = false;
        bool jumpbug = false;
        bool pixelsurf = false;
        int  pixelsurf_method = 0;
        bool pixelsurf_silent = false;
        bool pixelsurf_fast_fall = false;
        bool pixelsurf_free_yaw = false;
        bool pixelsurf_assist = false;
        int  pixelsurf_fov = 90;
        bool pixelsurf_accel = false;
        bool edgebug = false;
        int  edgebug_method = 0;
        int  edgebug_ticks = 64;
        bool edgebug_only_velocity = false;
        bool edgebug_lock_camera = false;
        bool edgebug_draw_path = false;
        int  edgebug_path_color[4] = {255, 255, 255, 255};
        // Per-feature feedback (source's chat.edgebug / hitsound.edgebug / chat.pixelsurf)
        bool chatEdgebug = false, chatPixelsurf = false, ebSound = false;
        int  ebSoundType = 0, ebSoundVolume = 25;
        int  edgebug_assist_chance = 70;
        bool fastladder = false;
        bool quickstop = false;
        bool moonwalk = false;
        bool minijump = false;
        bool longjump = false;
        bool longjump_adaptive = false;
        bool longjump_stop_let_go = true, longjump_stop_landed = true, longjump_stop_time = true;
        float longjump_adaptive_time = 0.3f;
        bool crouchhop = false;
        bool blockbot = false;
        int  blockbot_mode = 0;
        bool blockbot_autojump = false;
        bool blockbot_draw = false;
        int  blockbot_color[4] = {0, 255, 255, 255};
        int  blockbot_head_color[4] = {255, 255, 0, 255};

        // Per-feature binds (Dolipane's Feature::bind).
        Bind bhopBind, strafeBind, edgejumpBind, jumpbugBind, pixelsurfBind;
        Bind edgebugBind, quickstopBind, moonwalkBind, fastladderBind;
        Bind minijumpBind, longjumpBind, crouchhopBind, blockbotBind;
    };
    Settings& settings();

} // namespace Doli
