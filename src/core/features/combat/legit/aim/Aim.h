#pragma once
#include <cstdint>

namespace Aim {

    // Target selection order when several enemies are inside the FOV.
    enum Priority : int {
        Priority_Crosshair = 0, // closest to where you are already looking
        Priority_LowestHp = 1,
        Priority_Distance = 2,
        Priority_Count = 3,
    };

    void Tick();

    bool IsEnabled();
    void SetEnabled(bool enabled);

    int  GetKey();
    void SetKey(int key);

    float GetFov();
    void SetFov(float fov);

    int  GetSmooth();
    void SetSmooth(int smooth);

    uint32_t GetHitboxes();
    void SetHitboxes(uint32_t mask);

    bool IsTeamCheck();
    void SetTeamCheck(bool enabled);

    bool IsHumanize();
    void SetHumanize(bool enabled);

    float GetHumanizeAmount();
    void  SetHumanizeAmount(float amount);

    bool IsMultiPoint();
    void SetMultiPoint(bool enabled);

    float GetMultiPointScale();
    void SetMultiPointScale(float scale);

    int  GetPriority();
    void SetPriority(int priority);
}
