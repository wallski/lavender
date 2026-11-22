#pragma once
#include <cstdint>

namespace WeaponState {

    struct Data {
        uintptr_t weapon = 0;
        uintptr_t vdata = 0;

        int   itemDef = 0;
        int   type = 0;
        int   clip = 0;
        int   numBullets = 0;
        int   nextPrimaryTick = 0;

        bool  reload = false;
        bool  valid = false;

        float damage = 0.0f;
        float headshotMultiplier = 4.0f;
        float armorRatio = 0.5f;
        float penetration = 0.0f;
        float range = 8192.0f;
        float rangeModifier = 0.98f;
        float spread = 0.0f;
        float maxSpeed = 250.0f;
        float recoilIndex = 0.0f;
        float cycleTime = 0.015625f;
    };

    Data Get();
    int  GetTickBase(uintptr_t controller);
    bool CanFire(const Data& data, int tickBase);
    bool IsGunType(int type);
}