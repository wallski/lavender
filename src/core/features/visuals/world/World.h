#pragma once
#include <cstdint>

namespace World {

    bool Initialize();
    void Shutdown();
    void OnLevelChange();

    bool  IsFogEnabled();
    void  SetFogEnabled(bool enabled);

    float GetFogDensity();
    void  SetFogDensity(float value);

    float GetFogAnisotropy();
    void  SetFogAnisotropy(float value);

    float GetFogDrawDistance();
    void  SetFogDrawDistance(float value);

    float* GetFogColor();
    void   SetFogColor(const float color[4]);

    bool  IsBloomEnabled();
    void  SetBloomEnabled(bool enabled);

    float GetBloomValue();
    void  SetBloomValue(float value);

    bool  IsGammaEnabled();
    void  SetGammaEnabled(bool enabled);

    float GetGammaValue();
    void  SetGammaValue(float value);

    bool  IsDofEnabled();
    void  SetDofEnabled(bool enabled);

    float GetDofNearBlurry();
    void  SetDofNearBlurry(float value);

    float GetDofNearCrisp();
    void  SetDofNearCrisp(float value);

    float GetDofFarCrisp();
    void  SetDofFarCrisp(float value);

    float GetDofFarBlurry();
    void  SetDofFarBlurry(float value);

    bool  IsWetnessEnabled();
    void  SetWetnessEnabled(bool enabled);

    float GetWetnessDensity();
    void  SetWetnessDensity(float value);

    float GetWetnessSpeed();
    void  SetWetnessSpeed(float value);

    bool  IsWindEnabled();
    void  SetWindEnabled(bool enabled);

    float GetWindStrength();
    void  SetWindStrength(float value);

    float GetWindDirection();
    void  SetWindDirection(float value);

    float GetWindTurbulence();
    void  SetWindTurbulence(float value);

    enum class WeatherType : int {
        Snow = 0,
        Rain = 1,
        Stars = 2,
    };

    bool   IsWeatherEnabled();
    void   SetWeatherEnabled(bool enabled);

    int    GetWeatherType();
    void   SetWeatherType(int type);

    float* GetWeatherColor();
    void   SetWeatherColor(const float color[4]);

    void OnTick();
}
