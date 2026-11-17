#pragma once
#include <cstdint>
#include "Materials.h"

namespace Chams {

    enum class Target : int {
        Enemy = 0,
        Team = 1,
        Local = 2,
        EnemyRagdoll = 3,
        TeamRagdoll = 4,
        LocalRagdoll = 5,
        ItemPistol = 6,
        ItemSmg = 7,
        ItemRifle = 8,
        ItemShotgun = 9,
        ItemSniper = 10,
        ItemOther = 11,
        Count = 12,
    };

    enum class Layer : int {
        Primary = 0,
        Secondary = 1,
        Overlay = 2,
        Count = 3,
    };

    bool Initialize();
    void Shutdown();

    bool IsHookActive();

    bool IsTargetEnabled(Target target);
    void SetTargetEnabled(Target target, bool enabled);

    bool IsLayerEnabled(Target target, Layer layer);
    void SetLayerEnabled(Target target, Layer layer, bool enabled);

    int GetLayerMaterial(Target target, Layer layer);
    void SetLayerMaterial(Target target, Layer layer, int material);

    bool IsLayerOccluded(Target target, Layer layer);
    void SetLayerOccluded(Target target, Layer layer, bool occluded);

    float* GetLayerColor(Target target, Layer layer);
    void SetLayerColor(Target target, Layer layer, const float color[4]);

    const char* TargetName(Target target);
    const char* LayerName(Layer layer);

    void OnSortCall(void* array, uint32_t count);
}