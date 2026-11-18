#pragma once
#include <cstdint>
#include "CombatShared.h"

namespace Spread {

    bool Initialize();
    void Shutdown();
    bool Ready();

    float GetInaccuracy(uintptr_t weapon);
    float GetWeaponSpread(uintptr_t weapon);

    uint32_t GetSeed(const Vec3& angles, int tick);

    void CalculateSpread(int itemDefIndex, int numBullets, int weaponMode,
        uint32_t seed, float inaccuracy, float spread, float recoilIndex,
        float* outX, float* outY);

    void AngleVectors(const Vec3& angles, Vec3* forward, Vec3* right, Vec3* up);
    Vec3 BulletDirection(const Vec3& angles, float spreadX, float spreadY);
}