#pragma once
#include "pch.h"
#include "imgui.h"

namespace Doli {
    struct VelocityHudSettings {
        bool enabled = false;      // show the compact velocity box
        bool showVz = true;        // show vertical speed as well
        bool opaque = false;       // false = transparent background, true = solid
        int  size = 26;            // font size of the speed number
        float alpha = 0.55f;       // background transparency when not opaque
        float x = -1.f, y = -1.f;  // -1 = default (left side, below crosshair)
    };
    VelocityHudSettings& velocityHudSettings();

    void velocityHudPush(float speed, float vz, bool ground); // from command thread
    void velocityHudClear();
    void velocityHudRender(); // from render thread (ImGui background drawlist)
}
