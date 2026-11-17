#pragma once
#include <cstdint>

namespace Glow {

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

    bool Initialize();
    void Shutdown();

    bool IsHookActive();

    bool IsEnabled(Target target);
    void SetEnabled(Target target, bool enabled);

    float* GetColor(Target target);
    void SetColor(Target target, const float color[4]);

    const char* TargetName(Target target);
}