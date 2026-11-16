#pragma once

namespace Grenade {

    void Render();
    void Shutdown();

    bool IsEnabled();
    void SetEnabled(bool enabled);

    bool IsShowBounces();
    void SetShowBounces(bool enabled);

    bool IsShowLanding();
    void SetShowLanding(bool enabled);

    bool IsShowAura();
    void SetShowAura(bool enabled);

    float* GetColor();
    void   SetColor(const float color[4]);

    float* GetSmokeColor();
    void   SetSmokeColor(const float color[4]);

    float* GetFireColor();
    void   SetFireColor(const float color[4]);

    float GetThickness();
    void  SetThickness(float thickness);
}