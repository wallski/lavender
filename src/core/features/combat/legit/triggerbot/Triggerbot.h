#pragma once
#include <cstdint>
#include "../../CombatShared.h"
#include "../../WeaponData.h"

namespace Triggerbot {

    bool Initialize();
    void Shutdown();

    bool IsEnabled();
    void SetEnabled(bool enabled);

    int GetKey();
    void SetKey(int key);

    bool GetTeamCheck();
    void SetTeamCheck(bool v);

    uint32_t GetHitboxes();
    void SetHitboxes(uint32_t mask);

    int GetDelayMs();
    void SetDelayMs(int ms);

    bool IsSeedTrigger();
    void SetSeedTrigger(bool enabled);

    bool IsAutowall();
    void SetAutowall(bool enabled);

    int GetMinDamage();
    void SetMinDamage(int damage);

    float AutowallDamage(const Vec3& start, const Vec3& end, uintptr_t localPawn,
        int localTeam, const WeaponData::Entry& weapon);

    void Tick();
}
