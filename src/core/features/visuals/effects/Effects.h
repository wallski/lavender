#pragma once
#include <cstdint>

namespace Effects {

    bool Initialize();
    void Shutdown();

    bool  IsTracerEnabled();
    void  SetTracerEnabled(bool enabled);

    float* GetTracerColor();
    void   SetTracerColor(const float color[4]);

    float GetTracerDuration();
    void  SetTracerDuration(float duration);
}