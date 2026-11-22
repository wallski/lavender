#pragma once
#include "pch.h"

// Hit feedback for the ported movement features — the sound half of Doliprane's features/hitfx.cpp
// and the chat half of ui/chat.cpp.  Nova has no game-event / HUD-chat hook for these, so:
//   * the sound is produced locally with PlaySoundA (a generated tone, or an optional external
//     .wav / an extracted CS:GO sound file).  The kSoundNames / kSoundPaths tables are kept
//     verbatim from hitfx.hpp so the menu/config indices match the source.
//   * the chat line is LOGGED only (Log()), because Nova exposes no client-side chat print helper.
//     See the report for the exact limitation and what a real chat hook would need.
//
// Nothing here calls into any feature: the feature files call onEdgeBugHit() / onPixelSurfHit() /
// onJumpBugHit() at their existing "hit" judgments, and Renderer.cpp is not involved.

namespace Doli::Feedback {

    // hitfx.hpp: kSoundNames / kSoundPaths (index 5 is the custom choice, no fixed path).
    inline constexpr const char* kSoundNames[] = {
        "beep", "bell", "blip", "skeet", "night vision",
        "custom", "shop click", "home click", "timer bell", "killcard",
        "bullet casing", "coin pickup", "item drop", "popcan", "key press",
    };
    inline constexpr const char* kSoundPaths[] = {
        "sounds\\ui\\beep07",
        "sounds\\buttons\\bell1",
        "sounds\\buttons\\blip1",
        "sounds\\buttons\\light_power_on_switch_01",
        "sounds\\items\\nvg_on",
        nullptr,
        "sounds\\ui\\panorama\\mainmenu_press_shop_01",
        "sounds\\ui\\panorama\\mainmenu_press_home_01",
        "sounds\\training\\timer_bell",
        "sounds\\ui\\killcard_1",
        "sounds\\weapons\\fx\\tink\\bullet_casing_07",
        "sounds\\ui\\coin_pickup_01",
        "sounds\\ui\\item_drop",
        "sounds\\physics\\metal\\metal_popcan_impact_hard3",
        "sounds\\weapons\\c4\\key_press7",
    };
    inline constexpr int kSoundCount = 15;
    inline constexpr int kSoundCustom = 5;

    struct FeedbackSettings {
        bool  soundEnabled = true;   // master switch for both sounds
        bool  hitSound = true;       // play on a generic "hit"
        bool  edgeSound = true;      // play on edge bug / pixel surf / jump bug hits
        bool  chatEnabled = true;    // log the chat-style line (no in-game chat in Nova)
        int   hitSoundType = 0;      // index into kSoundNames
        int   edgeSoundType = 0;
        float hitVolume = 25.f;      // 0..100
        float edgeVolume = 25.f;
        char  customWav[260] = "";   // optional external .wav passed to PlaySoundA(SND_FILENAME)
    };
    FeedbackSettings& feedbackSettings();

    // Direct sound API. Respects soundEnabled. `type` is an index into kSoundNames; `volume` is 0..100.
    void playHitSound(int type, float volume);
    void playEdgeSound(int type, float volume);

    // Sound (+ optional chat) from a kind string: "hit", "edgebug", "pixelsurf", "jumpbug".
    // Case/space insensitive; the movement kinds use edgeSound + the chat line.
    void fire(const char* kind);

    // The three call sites the feature files should use at their "hit" judgments.
    // `speed` (u/s, optional) is only used in the logged chat line's detail.
    void onEdgeBugHit(float speed = 0.f);
    void onPixelSurfHit(float speed = 0.f);
    void onJumpBugHit(float speed = 0.f);

    // Direct chat-style line (logged, not printed in-game).
    void chatLine(const char* message);

    // Kept for symmetry with the rest of the Doli modules. render() is a no-op today because
    // there is no in-game chat surface; clear() drops any queued lines.
    void render();
    void clear();

} // namespace Doli::Feedback
