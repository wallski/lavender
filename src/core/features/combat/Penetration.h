#pragma once
#include <cstdint>
#include "../../math/math.hpp"
#include "WeaponState.h"

namespace Penetration {

    struct Result {
        bool  valid = false;
        bool  penetrated = false;
        float damage = 0.0f;
        float rawDamage = 0.0f;
        float distance = 0.0f;
        int   hitgroup = 0;
        int   records = 0;
        int   walls = 0;
        uintptr_t hitEntity = 0;
    };

    Result Run(const math::vector3& start, const math::vector3& end,
        const WeaponState::Data& weapon, uintptr_t targetPawn,
        uintptr_t localPawn, int localTeam, int hitgroup);

    float MaxDamage(const WeaponState::Data& weapon, int hitgroup,
        int targetArmor, bool hasHelmet, int targetTeam = 0);

    float ScaleDamage(const WeaponState::Data& weapon, int hitgroup,
        int targetArmor, bool hasHelmet, float damage, int targetTeam = 0);
}