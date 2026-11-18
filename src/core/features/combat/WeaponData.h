#pragma once
#include <cstdint>
#include "CombatShared.h"

namespace WeaponData {

    struct Entry {
        uintptr_t weapon = 0;
        uintptr_t vdata = 0;

        int   defIndex = 0;
        int   weaponType = 0;
        int   weaponCategory = 0;
        bool  isFullAuto = false;
        bool  isMelee = false;
        bool  isRevolver = false;
        bool  hasBurstMode = false;
        bool  unzoomsAfterShot = false;
        int   numBullets = 1;
        int   weaponMode = 0;

        int   damage = 0;
        int   clip = 0;
        int   maxClip = 0;
        int   nextPrimaryAttackTick = 0;

        float headshotMultiplier = 1.0f;
        float armorRatio = 1.0f;
        float penetration = 0.0f;
        float range = 0.0f;
        float rangeModifier = 0.0f;
        float cycleTime = 0.0f;
        float spread = 0.0f;
        float inaccuracyStand = 0.0f;
        float inaccuracyCrouch = 0.0f;
        float inaccuracyMove = 0.0f;
        float inaccuracyJump = 0.0f;
        float inaccuracyLand = 0.0f;
        float inaccuracyLadder = 0.0f;
        float inaccuracyFire = 0.0f;
        float inaccuracyReload = 0.0f;
        float accuracyPenalty = 0.0f;
        float recoilIndex = 0.0f;

        char  name[48] = {};
    };

    bool ReadActive(Entry& out);
    bool Read(uintptr_t weapon, Entry& out);

    bool IsValid(const Entry& entry);
    bool IsGun(const Entry& entry);

    CombatShared::ItemGroup Group(const Entry& entry);
    const char* GroupName(CombatShared::ItemGroup group);
    const char* TypeName(int weaponType);
}