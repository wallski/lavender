#include "pch.h"
#include "WeaponState.h"
#include "../../../config/OffsetConfig.h"
#include "../../../core/systems/schemas/Schemas.h"
#include "../../../core/features/combat/CombatShared.h"
#include "../../math/hash.hpp"

namespace WeaponState {

    static uintptr_t SafePtr(uintptr_t address) {
        if (address < 0x10000) return 0;
        __try { return *reinterpret_cast<uintptr_t*>(address); }
        __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
    }

    template <typename T>
    static T SafeRead(uintptr_t address, T fallback = T{}) {
        if (address < 0x10000) return fallback;
        __try { return *reinterpret_cast<T*>(address); }
        __except (EXCEPTION_EXECUTE_HANDLER) { return fallback; }
    }

    int GetTickBase(uintptr_t controller) {
        if (!controller) return 0;
        const auto off = SCHEMA("CBasePlayerController", "m_nTickBase"_hash);
        return off ? SafeRead<int>(controller + off) : 0;
    }

    bool IsGunType(int type) {
        return type >= 1 && type <= 6;
    }

    Data Get() {
        Data d{};

        const auto pawn = CombatShared::GetLocalPawn();
        if (!pawn || !OffsetConfig::fields.m_pWeaponServices) return d;

        const auto services = SafePtr(pawn + OffsetConfig::fields.m_pWeaponServices);
        if (!services || !OffsetConfig::fields.m_hActiveWeapon) return d;

        const auto handle = SafeRead<std::uint32_t>(services + OffsetConfig::fields.m_hActiveWeapon);
        if (!handle || handle == 0xffffffff) return d;

        d.weapon = CombatShared::GetEntityByHandle(handle);
        if (d.weapon < 0x10000) return d;

        if (!OffsetConfig::fields.m_nSubclassID) return d;
        d.vdata = SafePtr(d.weapon + OffsetConfig::fields.m_nSubclassID + 0x8);
        if (d.vdata < 0x10000) return d;

        d.type = SafeRead<int>(d.vdata + SCHEMA("CCSWeaponBaseVData", "m_WeaponType"_hash));
        d.damage = static_cast<float>(SafeRead<int>(d.vdata + SCHEMA("CCSWeaponBaseVData", "m_nDamage"_hash)));
        d.penetration = SafeRead<float>(d.vdata + SCHEMA("CCSWeaponBaseVData", "m_flPenetration"_hash));
        d.range = SafeRead<float>(d.vdata + SCHEMA("CCSWeaponBaseVData", "m_flRange"_hash), 8192.0f);
        d.rangeModifier = SafeRead<float>(d.vdata + SCHEMA("CCSWeaponBaseVData", "m_flRangeModifier"_hash), 0.98f);
        d.armorRatio = SafeRead<float>(d.vdata + SCHEMA("CCSWeaponBaseVData", "m_flArmorRatio"_hash), 0.5f);
        d.headshotMultiplier = SafeRead<float>(d.vdata + SCHEMA("CCSWeaponBaseVData", "m_flHeadshotMultiplier"_hash), 4.0f);
        d.numBullets = SafeRead<int>(d.vdata + SCHEMA("CCSWeaponBaseVData", "m_nNumBullets"_hash), 1);
        d.spread = SafeRead<float>(d.vdata + SCHEMA("CCSWeaponBaseVData", "m_flSpread"_hash));
        d.maxSpeed = SafeRead<float>(d.vdata + SCHEMA("CCSWeaponBaseVData", "m_flMaxSpeed"_hash), 250.0f);
        d.cycleTime = SafeRead<float>(d.vdata + SCHEMA("CCSWeaponBaseVData", "m_flCycleTime"_hash), 0.015625f);

        d.clip = SafeRead<int>(d.weapon + SCHEMA("C_BasePlayerWeapon", "m_iClip1"_hash));
        d.reload = SafeRead<bool>(d.weapon + SCHEMA("C_CSWeaponBase", "m_bInReload"_hash));
        d.nextPrimaryTick = SafeRead<int>(d.weapon + SCHEMA("C_BasePlayerWeapon", "m_nNextPrimaryAttackTick"_hash));
        d.recoilIndex = SafeRead<float>(d.weapon + SCHEMA("C_CSWeaponBase", "m_flRecoilIndex"_hash));

        const auto item = SafePtr(d.weapon
            + SCHEMA("C_EconEntity", "m_AttributeManager"_hash)
            + SCHEMA("C_AttributeContainer", "m_Item"_hash));
        if (item >= 0x10000) {
            d.itemDef = SafeRead<std::uint16_t>(item + SCHEMA("C_EconItemView", "m_iItemDefinitionIndex"_hash));
        }

        if (d.damage <= 0.0f) d.damage = 30.0f;
        if (d.numBullets <= 0) d.numBullets = 1;
        if (d.armorRatio <= 0.0f) d.armorRatio = 0.5f;
        if (d.headshotMultiplier <= 0.0f) d.headshotMultiplier = 4.0f;

        d.valid = true;
        return d;
    }

    bool CanFire(const Data& data, int tickBase) {
        if (!data.valid || tickBase <= 0) return false;
        if (data.reload) return false;
        if (data.type != 0 && data.clip <= 0) return false;
        return tickBase >= data.nextPrimaryTick;
    }
}