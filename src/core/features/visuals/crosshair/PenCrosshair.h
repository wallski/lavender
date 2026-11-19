#pragma once

namespace PenCrosshair {

    bool Initialize();
    void Shutdown();
    void RenderOverlay();

    bool IsEnabled();
    void SetEnabled(bool enabled);

    float GetOpacity();
    void SetOpacity(float opacity);

    void GetPenetrableColor(float out[4]);
    void SetPenetrableColor(const float color[4]);

    void GetBlockedColor(float out[4]);
    void SetBlockedColor(const float color[4]);

}