#pragma once
#include <cstdint>

namespace Spotify {

    bool Initialize();
    void Shutdown();

    void Render();

    bool IsEnabled();
    void SetEnabled(bool enabled);

    float* GetAccentColor();
    void   SetAccentColor(const float color[4]);

    float* GetPosition();
    void   SetPosition(const float position[2]);

    float GetBackgroundOpacity();
    void  SetBackgroundOpacity(float opacity);

    float GetCornerRadius();
    void  SetCornerRadius(float radius);

    bool IsShowProgress();
    void SetShowProgress(bool enabled);

    bool IsShowTime();
    void SetShowTime(bool enabled);

    bool IsShowArtist();
    void SetShowArtist(bool enabled);
}
