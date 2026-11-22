#pragma once
#include "pch.h"
#include "imgui.h"

// Movement-feature indicator pop-ups — the "tags that flash when a move hits" part of Doliprane's
// ui/indicators.cpp (the detected flash, not the always-on live row).  A hit calls fire("EB") etc.;
// the tag pops up in the detected colour, fades in/out, and is drawn from render() with the
// background draw list (four diagonal black copies + the text = an outline).
//
// This is intentionally a *separate* render function: add `Doli::Indicators::render();` to
// Renderer::RenderFrame() (next to Doli::velocityHudRender()).  It does not touch any existing
// feature file and needs no game hook.

namespace Doli::Indicators {

    // Canonical display tags, in the source's priority order (kNames[] in indicators.hpp).
    inline constexpr const char* kTagEdgeBug   = "EB";
    inline constexpr const char* kTagPixelSurf = "PX";
    inline constexpr const char* kTagJumpBug   = "JB";
    inline constexpr const char* kTagMiniJump  = "MJ";
    inline constexpr const char* kTagLongJump  = "LJ";
    inline constexpr const char* kTagEdgeJump  = "LEJ";
    inline constexpr const char* kTagBhop      = "BH";
    inline constexpr const char* kTagStrafe    = "AS";
    inline constexpr const char* kTagCrouchHop = "CH";
    inline constexpr const char* kTagQuickStop = "QS";
    inline constexpr const char* kTagFastLadder= "FL";
    inline constexpr const char* kTagMoonwalk  = "MW";

    inline constexpr const char* kTagOrder[] = {
        kTagEdgeBug, kTagPixelSurf, kTagJumpBug, kTagMiniJump, kTagLongJump, kTagEdgeJump,
        kTagBhop, kTagStrafe, kTagCrouchHop, kTagQuickStop, kTagFastLadder, kTagMoonwalk,
    };
    inline constexpr int kTagCount = static_cast<int>(sizeof(kTagOrder) / sizeof(kTagOrder[0]));

    struct IndicatorsSettings {
        bool  enabled = true;           // master switch for the pop-ups
        float x = -1.f, y = -1.f;       // top-left of the stack; -1 = default (screen centre-right)
        float spacing = 26.f;           // vertical gap between two tags visible at the same time
        float fade = 0.35f;             // seconds spent fading in and out
        float alpha = 1.f;              // overall opacity (0..1)
        float duration = 1.5f;          // lifetime used when fire() omits it
        int   fontSize = 22;            // text size in pixels
        // Colour of a fired tag: the source's ind_detected_color (0, 255, 120).
        int   colorR = 0, colorG = 255, colorB = 120;
        // Per-tag on/off, in kTagOrder's order. fire() accepts both "EB" and the source's "eb"/"edgebug".
        bool  show[kTagCount] = {true, true, true, true, true, true, true, true, true, true, true, true};
    };
    IndicatorsSettings& indicatorsSettings();

    // Fire a tag. `tag` may be a canonical tag ("EB", "PX", "LEJ", ...) or the source's lower-case
    // name ("eb", "ps", "edgebug", "jump bug", ...); unknown strings are shown verbatim. Re-firing a
    // tag already on screen restarts its timer instead of stacking a duplicate.
    void fire(const char* tag, float durationSec = 1.5f);

    // Render thread, once a frame, after ImGui::NewFrame(): draws every active tag.
    void render();

    // Drop every active tag (level change / disconnect / menu reload).
    void clear();

} // namespace Doli::Indicators
