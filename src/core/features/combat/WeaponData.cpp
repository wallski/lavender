#include "pch.h"
#include "WeaponData.h"
#include "../../../config/OffsetConfig.h"
#include "../../../config/GeneratedOffsets.h"

namespace WeaponData {

    static bool IsUserPtr(uintptr_t p) {
        return p >= 0x10000 && p <= 0x00007FFFFFFFFFFFULL;
    }

    static uintptr_t ReadPtr(uintptr_t addr) {
        if (!IsUserPtr(addr)) return 0;
        __try { return *reinterpret_cast<uintptr_t*>(addr); }
        __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
    }

    static uint32_t ReadU32(uintptr_t addr) {
        if (!IsUserPtr(addr)) return 0;
        __try { return *reinterpret_cast<uint32_t*>(addr); }
        __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
    }

    static uint16_t ReadU16(uintptr_t addr) {
        if (!IsUserPtr(addr)) return 0;
        __try { return *reinterpret_cast<uint16_t*>(addr); }
        __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
    }

    static int ReadI32(uintptr_t addr) {
        if (!IsUserPtr(addr)) return 0;
        __try { return *reinterpret_cast<int*>(addr); }
        __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
    }

    static float ReadF32(uintptr_t addr) {
        if (!IsUserPtr(addr)) return 0.0f;
        __try { return *reinterpret_cast<float*>(addr); }
        __except (EXCEPTION_EXECUTE_HANDLER) { return 0.0f; }
    }

    static bool ReadBool(uintptr_t addr) {
        if (!IsUserPtr(addr)) return false;
        __try { return *reinterpret_cast<bool*>(addr); }
        __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    }

    static void CopySymbol(uintptr_t symbol, char* out, size_t outSize) {
        if (!out || outSize == 0) return;
        out[0] = '\0';

        const uintptr_t text = ReadPtr(symbol);
        if (!IsUserPtr(text)) return;

        __try {
            size_t i = 0;
            while (i + 1 < outSize) {
                const char c = *reinterpret_cast<const char*>(text + i);
                if (c == '\0') break;
                out[i] = c;
                i++;
            }
            out[i] = '\0';
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
            out[0] = '\0';
        }
    }

    bool Read(uintptr_t weapon, Entry& out) {
        out = Entry{};
        if (!IsUserPtr(weapon)) return false;

        const uintptr_t subclass = ReadPtr(
            weapon + OffsetConfig::fields.m_nSubclassID + 0x8);
        if (!IsUserPtr(subclass)) return false;

        out.weapon = weapon;
        out.vdata = subclass;

        out.defIndex = 0;
        if (OffsetConfig::fields.m_AttributeManager && OffsetConfig::fields.m_Item &&
            OffsetConfig::fields.m_iItemDefinitionIndex) {
            out.defIndex = (int)ReadU16(weapon + OffsetConfig::fields.m_AttributeManager
                + OffsetConfig::fields.m_Item + OffsetConfig::fields.m_iItemDefinitionIndex);
        }

        out.weaponType = (int)ReadI32(
            subclass + GeneratedOffsets::WeaponVData::m_WeaponType);
        out.weaponCategory = (int)ReadI32(
            subclass + GeneratedOffsets::WeaponVData::m_WeaponCategory);

        out.isFullAuto = ReadBool(subclass + GeneratedOffsets::WeaponVData::m_bIsFullAuto);
        out.isMelee = ReadBool(subclass + GeneratedOffsets::WeaponVData::m_bMeleeWeapon);
        out.isRevolver = ReadBool(subclass + GeneratedOffsets::WeaponVData::m_bIsRevolver);
        out.hasBurstMode = ReadBool(subclass + GeneratedOffsets::WeaponVData::m_bHasBurstMode);
        out.unzoomsAfterShot = ReadBool(subclass + GeneratedOffsets::WeaponVData::m_bUnzoomsAfterShot);

        out.numBullets = (int)ReadI32(
            subclass + GeneratedOffsets::WeaponVData::m_nNumBullets);
        if (out.numBullets < 1) out.numBullets = 1;

        if (OffsetConfig::fields.m_weaponMode) {
            out.weaponMode = ReadI32(weapon + OffsetConfig::fields.m_weaponMode);
        }

        out.damage = (int)ReadI32(subclass + GeneratedOffsets::WeaponVData::m_nDamage);
        out.headshotMultiplier = ReadF32(
            subclass + GeneratedOffsets::WeaponVData::m_flHeadshotMultiplier);
        out.armorRatio = ReadF32(
            subclass + GeneratedOffsets::WeaponVData::m_flArmorRatio);
        out.penetration = ReadF32(
            subclass + GeneratedOffsets::WeaponVData::m_flPenetration);
        out.range = ReadF32(subclass + GeneratedOffsets::WeaponVData::m_flRange);
        out.rangeModifier = ReadF32(
            subclass + GeneratedOffsets::WeaponVData::m_flRangeModifier);

        out.cycleTime = ReadF32(subclass + GeneratedOffsets::WeaponVData::m_flCycleTime);
        out.spread = ReadF32(subclass + GeneratedOffsets::WeaponVData::m_flSpread);
        out.inaccuracyStand = ReadF32(
            subclass + GeneratedOffsets::WeaponVData::m_flInaccuracyStand);
        out.inaccuracyCrouch = ReadF32(
            subclass + GeneratedOffsets::WeaponVData::m_flInaccuracyCrouch);
        out.inaccuracyMove = ReadF32(
            subclass + GeneratedOffsets::WeaponVData::m_flInaccuracyMove);
        out.inaccuracyJump = ReadF32(
            subclass + GeneratedOffsets::WeaponVData::m_flInaccuracyJump);
        out.inaccuracyLand = ReadF32(
            subclass + GeneratedOffsets::WeaponVData::m_flInaccuracyLand);
        out.inaccuracyLadder = ReadF32(
            subclass + GeneratedOffsets::WeaponVData::m_flInaccuracyLadder);
        out.inaccuracyFire = ReadF32(
            subclass + GeneratedOffsets::WeaponVData::m_flInaccuracyFire);
        out.inaccuracyReload = ReadF32(
            subclass + GeneratedOffsets::WeaponVData::m_flInaccuracyReload);

        if (OffsetConfig::fields.m_fAccuracyPenalty) {
            out.accuracyPenalty = ReadF32(
                weapon + OffsetConfig::fields.m_fAccuracyPenalty);
        }
        if (OffsetConfig::fields.m_flRecoilIndex) {
            out.recoilIndex = ReadF32(weapon + OffsetConfig::fields.m_flRecoilIndex);
        }
        if (OffsetConfig::fields.m_nNextPrimaryAttackTick) {
            out.nextPrimaryAttackTick = ReadI32(
                weapon + OffsetConfig::fields.m_nNextPrimaryAttackTick);
        }
        if (OffsetConfig::fields.m_iClip1) {
            out.clip = ReadI32(weapon + OffsetConfig::fields.m_iClip1);
        }
        if (OffsetConfig::fields.m_iMaxClip1) {
            out.maxClip = ReadI32(subclass + OffsetConfig::fields.m_iMaxClip1);
        }
        if (OffsetConfig::fields.m_szName) {
            CopySymbol(subclass + OffsetConfig::fields.m_szName, out.name, sizeof(out.name));
        }

        return out.damage > 0 || out.weaponType > 0;
    }

    bool ReadActive(Entry& out) {
        out = Entry{};
        if (!OffsetConfig::fields.m_pWeaponServices ||
            !OffsetConfig::fields.m_hActiveWeapon) {
            return false;
        }

        const uintptr_t pawn = CombatShared::GetLocalPawn();
        if (!IsUserPtr(pawn)) return false;

        const uintptr_t services = ReadPtr(pawn + OffsetConfig::fields.m_pWeaponServices);
        if (!IsUserPtr(services)) return false;

        const uint32_t handle = ReadU32(services + OffsetConfig::fields.m_hActiveWeapon);
        if (!handle || handle == 0xffffffff) return false;

        const uintptr_t weapon = CombatShared::GetEntityByHandle(handle);
        if (!IsUserPtr(weapon)) return false;

        return Read(weapon, out);
    }

    bool IsValid(const Entry& entry) {
        return IsUserPtr(entry.weapon) && IsUserPtr(entry.vdata) && entry.damage > 0;
    }

    bool IsGun(const Entry& entry) {
        return entry.weaponType >= 1 && entry.weaponType <= 6;
    }

    CombatShared::ItemGroup Group(const Entry& entry) {
        switch (entry.weaponType) {
        case 1: return CombatShared::ItemGroup::Pistol;
        case 2: return CombatShared::ItemGroup::Smg;
        case 3: return CombatShared::ItemGroup::Rifle;
        case 4: return CombatShared::ItemGroup::Shotgun;
        case 5: return CombatShared::ItemGroup::Sniper;
        default: break;
        }
        return CombatShared::ItemGroup::Other;
    }

    const char* GroupName(CombatShared::ItemGroup group) {
        switch (group) {
        case CombatShared::ItemGroup::Pistol:  return "Pistol";
        case CombatShared::ItemGroup::Smg:     return "SMG";
        case CombatShared::ItemGroup::Rifle:   return "Rifle";
        case CombatShared::ItemGroup::Shotgun: return "Shotgun";
        case CombatShared::ItemGroup::Sniper:  return "Sniper";
        case CombatShared::ItemGroup::Other:   return "Other";
        default: break;
        }
        return "None";
    }

    const char* TypeName(int weaponType) {
        switch (weaponType) {
        case 0:  return "Knife";
        case 1:  return "Pistol";
        case 2:  return "SMG";
        case 3:  return "Rifle";
        case 4:  return "Shotgun";
        case 5:  return "Sniper";
        case 6:  return "Machinegun";
        case 7:  return "C4";
        case 8:  return "Taser";
        case 9:  return "Grenade";
        case 10: return "Equipment";
        case 11: return "Stackable";
        default: break;
        }
        return "Unknown";
    }
}