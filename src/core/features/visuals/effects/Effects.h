#pragma once
#include <cstdint>

namespace Effects {

    bool Initialize();
    void Shutdown();
    void OnLevelChange();

    bool  IsTracerEnabled();
    void  SetTracerEnabled(bool enabled);

    float* GetTracerColor();
    void   SetTracerColor(const float color[4]);

    float GetTracerDuration();
    void  SetTracerDuration(float duration);

    bool  IsDeathEffectEnabled();
    void  SetDeathEffectEnabled(bool enabled);

    float* GetDeathEffectColor();
    void   SetDeathEffectColor(const float color[4]);
}