#include "pch.h"
#include "Skins.h"
#include "SkinCatalog.h"
#include "KnifeCatalog.h"
#include "KnifeKits.h"
#include "core/diagnostics/Log.h"
#include "core/systems/schemas/Schemas.h"
#include "core/features/combat/CombatShared.h"
#include "core/features/visuals/skybox/Skybox.h"
#include "config/OffsetConfig.h"
#include "../../memory/PatternScan.h"
#include "../../math/hash.hpp"
#include <vector>
#include <cstdio>
#include <cmath>

namespace Skins {

    static volatile LONG g_enabled = 1;
    static std::vector<Entry> g_entries[2];
    static volatile LONG g_revision = 1;

    struct Applied {
        uintptr_t entity;
        int       def;
        int       targetDef;
        bool      hasSnapshot;
        bool      active;
        bool      refreshed;
        uint32_t  lastApply;
        int       kit;
        float     wear;
        int       seed;
        uint32_t  origKit;
        uint32_t  origSeed;
        uint32_t  origIdHigh;
        uint32_t  origIdLow;
        uint32_t  origAccount;
        uint32_t  origQuality;
        uint16_t  origDef;
        float     origWear;
        uint8_t   origInitialized;
    };

    static Applied g_applied[16] = {};

    static bool IsUserPtr(uintptr_t p) {
        return p >= 0x10000 && p < 0x7FFFFFFFFFFF;
    }

    static bool ReadPtr(uintptr_t addr, uintptr_t* out) {
        __try {
            *out = *(uintptr_t*)addr;
            return IsUserPtr(*out);
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
            return false;
        }
    }

    static bool ReadU32(uintptr_t addr, uint32_t* out) {
        __try {
            *out = *(uint32_t*)addr;
            return true;
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
            return false;
        }
    }

    static bool ReadU16(uintptr_t addr, uint16_t* out) {
        __try {
            *out = *(uint16_t*)addr;
            return true;
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
            return false;
        }
    }

    static bool ReadU8(uintptr_t addr, uint8_t* out) {
        __try {
            *out = *(uint8_t*)addr;
            return true;
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
            return false;
        }
    }

    static bool ReadF32(uintptr_t addr, float* out) {
        __try {
            *out = *(float*)addr;
            return true;
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
            return false;
        }
    }

    static bool WriteU32(uintptr_t addr, uint32_t value) {
        __try {
            *(uint32_t*)addr = value;
            return true;
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
            return false;
        }
    }

    static bool WriteU16(uintptr_t addr, uint16_t value) {
        __try {
            *(uint16_t*)addr = value;
            return true;
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
            return false;
        }
    }

    static bool WriteU8(uintptr_t addr, uint8_t value) {
        __try {
            *(uint8_t*)addr = value;
            return true;
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
            return false;
        }
    }

    static bool WriteF32(uintptr_t addr, float value) {
        __try {
            *(float*)addr = value;
            return true;
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
            return false;
        }
    }

    int IndexForDefIndex(int defIndex) {
        int index = SkinCatalog::FindWeapon(defIndex);
        if (index >= 0) return index;
        if ((defIndex >= 500 && defIndex <= 526) || defIndex == 42 || defIndex == 59) {
            return SkinCatalog::FindWeapon(500);
        }
        return -1;
    }

    static const char* NameForDef(int defIndex) {
        const int index = IndexForDefIndex(defIndex);
        if (index < 0) return "unknown";
        return SkinCatalog::WeaponAt(index).name;
    }

    static int TeamSlot(int team) {
        return team == kTeamCT ? 1 : 0;
    }

    void Initialize() {
        for (int s = 0; s < 2; s++) {
            g_entries[s].assign((size_t)SkinCatalog::WeaponCount(), Entry{ 0, 0.0f, 0, 0 });
        }
        memset(g_applied, 0, sizeof(g_applied));

        Log("[skins] catalog: %d weapons, knife %s\n",
            SkinCatalog::WeaponCount(),
            SkinCatalog::FindWeapon(500) >= 0 ? "present" : "missing");
    }

    void Shutdown() {
        g_entries[0].clear();
        g_entries[1].clear();
        memset(g_applied, 0, sizeof(g_applied));
    }

    bool IsEnabled() {
        return g_enabled != 0;
    }

    void SetEnabled(bool enabled) {
        InterlockedExchange(&g_enabled, enabled ? 1 : 0);
        InterlockedIncrement(&g_revision);
    }

    static bool ValidIndex(int weaponIndex) {
        return weaponIndex >= 0 && weaponIndex < (int)g_entries[0].size();
    }

    Entry GetEntry(int weaponIndex, int team) {
        if (!ValidIndex(weaponIndex)) return Entry{ 0, 0.0f, 0, 0 };
        return g_entries[TeamSlot(team)][(size_t)weaponIndex];
    }

    void SetKit(int weaponIndex, int team, int paintKit) {
        if (!ValidIndex(weaponIndex)) return;
        g_entries[TeamSlot(team)][(size_t)weaponIndex].kit = paintKit;
        InterlockedExchange(&g_enabled, 1);
        InterlockedIncrement(&g_revision);
    }

    void SetWear(int weaponIndex, int team, float wear) {
        if (!ValidIndex(weaponIndex)) return;
        if (wear < 0.0f) wear = 0.0f;
        if (wear > 1.0f) wear = 1.0f;
        g_entries[TeamSlot(team)][(size_t)weaponIndex].wear = wear;
        InterlockedExchange(&g_enabled, 1);
        InterlockedIncrement(&g_revision);
    }

    void SetSeed(int weaponIndex, int team, int seed) {
        if (!ValidIndex(weaponIndex)) return;
        g_entries[TeamSlot(team)][(size_t)weaponIndex].seed = seed;
        InterlockedExchange(&g_enabled, 1);
        InterlockedIncrement(&g_revision);
    }

    void SetModel(int weaponIndex, int team, int defIndex) {
        if (!ValidIndex(weaponIndex)) return;
        g_entries[TeamSlot(team)][(size_t)weaponIndex].model = defIndex;
        InterlockedExchange(&g_enabled, 1);
        InterlockedIncrement(&g_revision);
    }

    void ResetEntry(int weaponIndex, int team) {
        if (!ValidIndex(weaponIndex)) return;
        g_entries[TeamSlot(team)][(size_t)weaponIndex] = Entry{ 0, 0.0f, 0, 0 };
        InterlockedExchange(&g_enabled, 1);
        InterlockedIncrement(&g_revision);
    }

    void ResetEntry(int weaponIndex) {
        ResetEntry(weaponIndex, kTeamT);
        ResetEntry(weaponIndex, kTeamCT);
    }

    struct EconOffsets {
        uint32_t attrManager;
        uint32_t item;
        uint32_t defIndex;
        uint32_t itemIdHigh;
        uint32_t itemIdLow;
        uint32_t accountId;
        uint32_t initialized;
        uint32_t quality;
        uint32_t fallbackPaintKit;
        uint32_t fallbackSeed;
        uint32_t fallbackWear;
        uint32_t attrList;
        uint32_t attributes;
        uint32_t econReloadId;
        uint32_t myWeapons;
        uint32_t activeWeapon;
        uint32_t subclassId;
        uint32_t originalOwnerXuidLow;
        bool     ready;
    };

    static EconOffsets g_off = {};
    static bool g_loggedOffsets = false;

    static uintptr_t g_fnUpdateSkin = 0;
    static uintptr_t g_fnSetMeshMask = 0;
    static uintptr_t g_fnUpdateComposite = 0;
    static uintptr_t g_fnRegenerate = 0;
    static uintptr_t g_fnOnDataChanged = 0;
    static uintptr_t g_fnBuildMaterials = 0;
    static uintptr_t g_fnSubclassRefresh = 0;
    static uintptr_t g_fnModelPath = 0;
    static uintptr_t g_fnSetModel = 0;
    static bool g_loggedPatterns = false;

    static constexpr uint32_t kCompositeOffset = 0x610;

    static int g_vecPtrOffset = -1;
    static int g_vecSizeOffset = -1;
    static uintptr_t g_trackedPawn = 0;
    static uintptr_t g_lastActiveWeapon = 0;
    static uint32_t g_accountId = 1;

    static uintptr_t FindFirst(const char* const* patterns, int count) {
        for (int i = 0; i < count; i++) {
            const uintptr_t address = Memory::FindPattern("client.dll", patterns[i]);
            if (address) return address;
        }
        return 0;
    }

    static bool ResolveOffsets() {
        if (g_off.ready) return true;

        g_off.attrManager = SCHEMA("C_EconEntity", "m_AttributeManager"_hash);
        g_off.item = SCHEMA("C_AttributeContainer", "m_Item"_hash);
        g_off.defIndex = SCHEMA("C_EconItemView", "m_iItemDefinitionIndex"_hash);
        g_off.itemIdHigh = SCHEMA("C_EconItemView", "m_iItemIDHigh"_hash);
        g_off.itemIdLow = SCHEMA("C_EconItemView", "m_iItemIDLow"_hash);
        g_off.accountId = SCHEMA("C_EconItemView", "m_iAccountID"_hash);
        g_off.initialized = SCHEMA("C_EconItemView", "m_bInitialized"_hash);
        g_off.quality = SCHEMA("C_EconItemView", "m_iEntityQuality"_hash);
        g_off.fallbackPaintKit = SCHEMA("C_EconEntity", "m_nFallbackPaintKit"_hash);
        g_off.fallbackSeed = SCHEMA("C_EconEntity", "m_nFallbackSeed"_hash);
        g_off.fallbackWear = SCHEMA("C_EconEntity", "m_flFallbackWear"_hash);
        g_off.attrList = SCHEMA("C_EconItemView", "m_AttributeList"_hash);
        g_off.attributes = SCHEMA("CAttributeList", "m_Attributes"_hash);
        g_off.econReloadId = SCHEMA("C_CSWeaponBase", "m_nCustomEconReloadEventId"_hash);
        g_off.myWeapons = SCHEMA("CPlayer_WeaponServices", "m_hMyWeapons"_hash);
        g_off.activeWeapon = SCHEMA("CPlayer_WeaponServices", "m_hActiveWeapon"_hash);
        g_off.subclassId = SCHEMA("C_BaseEntity", "m_nSubclassID"_hash);
        g_off.originalOwnerXuidLow = SCHEMA("C_EconEntity", "m_OriginalOwnerXuidLow"_hash);

        g_off.ready = g_off.attrManager && g_off.item && g_off.defIndex &&
            g_off.itemIdHigh && g_off.fallbackPaintKit && g_off.myWeapons;

        static const char* const kUpdateSkinPatterns[] = {
            "40 55 56 41 57 48 8D 6C 24 ? 48 81 EC D0 00 00 00",
            "40 55 53 41 57 48 8D AC 24 00 FE FF FF 48 81 EC 00 03 00 00 44 0F B6 FA 48 8B D9",
            "48 89 5C 24 08 48 89 74 24 10 57 48 83 EC 20 8B DA 48 8B F9 E8"
        };
        static const char* const kMeshMaskPatterns[] = {
            "48 89 5C 24 ? 48 89 74 24 ? 57 48 83 EC ? 48 8D 99 ? ? ? ? 48 8B 71"
        };
        static const char* const kCompositePatterns[] = {
            "48 89 5C 24 10 48 89 6C 24 18 48 89 74 24 20 57 41 56 41 57 48 83 EC 20 44 0F B6 F2 48 8B F9"
        };
        static const char* const kRegeneratePatterns[] = {
            "48 83 EC ? E8 ? ? ? ? 48 85 C0 0F 84 ? ? ? ? 48 8B 10"
        };
        static const char* const kOnDataChangedPatterns[] = {
            "48 89 5C 24 08 57 48 83 EC 20 8B FA 48 8B D9 E8 ? ? ? ? 48 8B CB E8 ? ? ? ? 48 85 C0 74 ? 48 8B CB"
        };
        static const char* const kBuildMaterialsPatterns[] = {
            "48 85 C9 0F 84 ? ? ? ? 55 56 57 41 56 41 57 48 8D AC 24 60 FD FF FF 48 81 EC A0 03 00 00"
        };
        static const char* const kSetSubclassPatterns[] = {
            "40 53 48 83 EC 20 48 8B D9 E8 ? ? ? ? 48 83 BB 88 03 00 00 00"
        };
        static const char* const kModelPathPatterns[] = {
            "48 89 5C 24 10 56 48 83 EC 20 48 8B 1D ? ? ? ?"
        };
        static const char* const kSetModelPatterns[] = {
            "40 53 48 83 EC 20 48 8B D9 4C 8B C2 48 8B 0D ? ? ? ?"
        };

        if (!g_fnUpdateSkin) g_fnUpdateSkin = FindFirst(kUpdateSkinPatterns, 3);
        if (!g_fnSetMeshMask) g_fnSetMeshMask = FindFirst(kMeshMaskPatterns, 1);
        if (!g_fnUpdateComposite) g_fnUpdateComposite = FindFirst(kCompositePatterns, 1);
        if (!g_fnRegenerate) g_fnRegenerate = FindFirst(kRegeneratePatterns, 1);
        if (!g_fnOnDataChanged) g_fnOnDataChanged = FindFirst(kOnDataChangedPatterns, 1);
        if (!g_fnBuildMaterials) g_fnBuildMaterials = FindFirst(kBuildMaterialsPatterns, 1);
        if (!g_fnSubclassRefresh) g_fnSubclassRefresh = FindFirst(kSetSubclassPatterns, 1);
        if (!g_fnModelPath) g_fnModelPath = FindFirst(kModelPathPatterns, 1);

        int setModelCandidates = 0;
        if (!g_fnSetModel) {
            const std::vector<uintptr_t> matches = Memory::FindAllPatterns("client.dll", kSetModelPatterns[0]);
            setModelCandidates = (int)matches.size();
            for (const uintptr_t candidate : matches) {
                uint8_t lead = 0;
                uint8_t lea = 0;
                uint8_t rsp = 0;
                if (!ReadU8(candidate + 0x13, &lead) ||
                    !ReadU8(candidate + 0x14, &lea) ||
                    !ReadU8(candidate + 0x15, &rsp)) continue;
                if (lead == 0x48 && lea == 0x8D && rsp == 0x54) {
                    g_fnSetModel = candidate;
                    break;
                }
            }
        }

        if (!g_loggedOffsets) {
            g_loggedOffsets = true;
            Log("[skins] econ offsets: attrMgr=0x%X item=0x%X def=0x%X idHigh=0x%X idLow=0x%X account=0x%X init=0x%X quality=0x%X kit=0x%X seed=0x%X wear=0x%X myWeapons=0x%X active=0x%X\n",
                g_off.attrManager, g_off.item, g_off.defIndex, g_off.itemIdHigh,
                g_off.itemIdLow, g_off.accountId, g_off.initialized, g_off.quality,
                g_off.fallbackPaintKit, g_off.fallbackSeed, g_off.fallbackWear,
                g_off.myWeapons, g_off.activeWeapon);
            Log("[skins] econ offsets 2: attrList=0x%X attributes=0x%X reloadId=0x%X subclass=0x%X xuidLow=0x%X\n",
                g_off.attrList, g_off.attributes, g_off.econReloadId, g_off.subclassId,
                g_off.originalOwnerXuidLow);
        }

        if (!g_loggedPatterns) {
            g_loggedPatterns = true;
            Log("[skins] patterns: updateSkin=0x%llX meshMask=0x%llX composite=0x%llX regenerate=0x%llX onDataChanged=0x%llX compositeOff=0x%X\n",
                (unsigned long long)g_fnUpdateSkin,
                (unsigned long long)g_fnSetMeshMask,
                (unsigned long long)g_fnUpdateComposite,
                (unsigned long long)g_fnRegenerate,
                (unsigned long long)g_fnOnDataChanged,
                kCompositeOffset);
            Log("[skins] patterns 2: buildMaterials=0x%llX\n", (unsigned long long)g_fnBuildMaterials);
            Log("[skins] patterns 3: subclassRefresh=0x%llX modelPath=0x%llX setModel=0x%llX (candidates %d)\n",
                (unsigned long long)g_fnSubclassRefresh,
                (unsigned long long)g_fnModelPath,
                (unsigned long long)g_fnSetModel,
                setModelCandidates);

            if (!g_fnUpdateSkin) Log("[skins] warning: updateSkin pattern not found\n");
            if (!g_fnSetMeshMask) Log("[skins] warning: setMeshMask pattern not found\n");
            if (!g_fnUpdateComposite) Log("[skins] warning: updateComposite pattern not found\n");
            if (!g_fnRegenerate) Log("[skins] warning: regenerate pattern not found\n");
            if (!g_fnOnDataChanged) Log("[skins] warning: onDataChanged pattern not found\n");
            if (!g_fnBuildMaterials) Log("[skins] warning: buildMaterials pattern not found\n");
            if (!g_fnSubclassRefresh) Log("[skins] warning: subclassRefresh pattern not found\n");
            if (!g_fnModelPath) Log("[skins] warning: modelPath pattern not found\n");
            if (!g_fnSetModel) Log("[skins] warning: setModel pattern not found\n");
        }

        return g_off.ready;
    }

    static uint16_t ReadDefIndex(uintptr_t weapon) {
        uint16_t def = 0;
        if (!ReadU16(weapon + g_off.attrManager + g_off.item + g_off.defIndex, &def)) return 0;
        return def;
    }

    static bool LooksLikeWeapon(uintptr_t entity) {
        if (!IsUserPtr(entity)) return false;
        const uint16_t def = ReadDefIndex(entity);
        if (def == 0 || def > 600) return false;
        const char* schema = CombatShared::GetSchemaName(entity);
        if (!schema || !schema[0]) return false;
        return strstr(schema, "Weapon") != nullptr || strstr(schema, "Knife") != nullptr ||
            strstr(schema, "EconEntity") != nullptr;
    }

    static bool ProbeVectorLayout(uintptr_t services, int* ptrOffset, int* sizeOffset) {
        static const int kPtrCandidates[] = { 0, 8, 0x10 };
        static const int kSizeCandidates[] = { 0x10, 8, 0 };

        int bestPtr = -1;
        int bestSize = -1;
        int bestValid = 0;
        uint32_t bestCount = 0;

        for (int p = 0; p < 3; p++) {
            for (int s = 0; s < 3; s++) {
                if (kPtrCandidates[p] == kSizeCandidates[s]) continue;

                uintptr_t list = 0;
                uint32_t count = 0;
                if (!ReadPtr(services + g_off.myWeapons + kPtrCandidates[p], &list)) continue;
                if (!ReadU32(services + g_off.myWeapons + kSizeCandidates[s], &count)) continue;
                if (count == 0 || count > 64) continue;

                int valid = 0;
                const uint32_t probeCount = count < 4 ? count : 4;
                for (uint32_t i = 0; i < probeCount; i++) {
                    uint32_t handle = 0;
                    if (!ReadU32(list + (uintptr_t)i * 4, &handle)) break;
                    if (!handle) continue;

                    const uintptr_t entity = CombatShared::GetEntityByHandle(handle);
                    if (LooksLikeWeapon(entity)) valid++;
                }

                const bool better = valid > bestValid ||
                    (valid == bestValid && valid > 0 && count < bestCount);
                if (better) {
                    bestPtr = kPtrCandidates[p];
                    bestSize = kSizeCandidates[s];
                    bestValid = valid;
                    bestCount = count;
                }
            }
        }

        if (bestPtr < 0 || bestValid == 0) return false;

        *ptrOffset = bestPtr;
        *sizeOffset = bestSize;
        Log("[skins] weapon list layout: size +0x%X, data +0x%X (count %u, verified %d)\n",
            bestSize, bestPtr, bestCount, bestValid);
        return true;
    }

    static Applied* FindApplied(uintptr_t entity) {
        for (int i = 0; i < 16; i++) {
            if (g_applied[i].entity == entity) return &g_applied[i];
        }
        return nullptr;
    }

    static Applied* ClaimApplied(uintptr_t entity) {
        for (int i = 0; i < 16; i++) {
            if (g_applied[i].entity == entity) return &g_applied[i];
        }

        for (int i = 0; i < 16; i++) {
            if (g_applied[i].entity == 0) {
                g_applied[i] = Applied{};
                g_applied[i].entity = entity;
                return &g_applied[i];
            }
        }

        g_applied[0] = Applied{};
        g_applied[0].entity = entity;
        return &g_applied[0];
    }

    static const DWORD kReapplyMs = 750;

    static bool OwnedByLocal(uintptr_t weapon) {
        if (!g_off.originalOwnerXuidLow) return true;
        if (g_accountId <= 1) return true;
        uint32_t xuid = 0;
        if (!ReadU32(weapon + g_off.originalOwnerXuidLow, &xuid)) return true;
        if (xuid == 0) return true;
        return xuid == g_accountId;
    }

    static void LogForeignOnce(uintptr_t weapon, int def) {
        static uintptr_t logged[16] = {};
        static int loggedCount = 0;
        for (int i = 0; i < loggedCount; i++) {
            if (logged[i] == weapon) return;
        }
        if (loggedCount < 16) logged[loggedCount++] = weapon;

        uint32_t xuid = 0;
        if (g_off.originalOwnerXuidLow) ReadU32(weapon + g_off.originalOwnerXuidLow, &xuid);
        Log("[skins] skip not-owned def=%d (%s) ent=0x%llX xuid=%u local=%u\n",
            def, NameForDef(def), (unsigned long long)weapon, xuid, g_accountId);
    }

    static bool MatchesEntry(uintptr_t weapon, const Entry& entry) {
        uint32_t kit = 0;
        uint32_t seed = 0;
        float wear = 0.0f;
        uint8_t initialized = 0;
        if (!ReadU32(weapon + g_off.fallbackPaintKit, &kit) || kit != (uint32_t)entry.kit) return false;
        if (!ReadU32(weapon + g_off.fallbackSeed, &seed) || seed != (uint32_t)entry.seed) return false;
        if (!ReadF32(weapon + g_off.fallbackWear, &wear) || fabsf(wear - entry.wear) > 0.0001f) return false;
        if (!ReadU8(weapon + g_off.attrManager + g_off.item + g_off.initialized, &initialized) || initialized != 1) return false;
        return true;
    }

    static bool MatchesOriginal(uintptr_t weapon, const Applied& applied) {
        if (!applied.hasSnapshot) return true;
        uint32_t kit = 0;
        uint32_t seed = 0;
        float wear = 0.0f;
        uint8_t initialized = 0;
        if (!ReadU32(weapon + g_off.fallbackPaintKit, &kit) || kit != applied.origKit) return false;
        if (!ReadU32(weapon + g_off.fallbackSeed, &seed) || seed != applied.origSeed) return false;
        if (!ReadF32(weapon + g_off.fallbackWear, &wear) || fabsf(wear - applied.origWear) > 0.0001f) return false;
        if (!ReadU8(weapon + g_off.attrManager + g_off.item + g_off.initialized, &initialized) ||
            initialized != applied.origInitialized) return false;
        uint16_t def = 0;
        if (!ReadU16(weapon + g_off.attrManager + g_off.item + g_off.defIndex, &def) ||
            def != applied.origDef) return false;
        return true;
    }

    static void SnapshotOriginals(uintptr_t weapon, Applied& applied) {
        const uintptr_t item = weapon + g_off.attrManager + g_off.item;

        applied.origKit = 0;
        applied.origSeed = 0;
        applied.origIdHigh = 0;
        applied.origIdLow = 0;
        applied.origAccount = 0;
        applied.origQuality = 0;
        applied.origWear = 0.0f;
        applied.origInitialized = 0;
        applied.origDef = 0;

        ReadU32(weapon + g_off.fallbackPaintKit, &applied.origKit);
        ReadU32(weapon + g_off.fallbackSeed, &applied.origSeed);
        ReadF32(weapon + g_off.fallbackWear, &applied.origWear);
        ReadU16(item + g_off.defIndex, &applied.origDef);
        ReadU32(item + g_off.itemIdHigh, &applied.origIdHigh);
        ReadU32(item + g_off.itemIdLow, &applied.origIdLow);
        ReadU32(item + g_off.accountId, &applied.origAccount);
        ReadU32(item + g_off.quality, &applied.origQuality);
        ReadU8(item + g_off.initialized, &applied.origInitialized);

        applied.hasSnapshot = true;
    }

    static bool LegacyForKit(int weaponIndex, int kit) {
        if (weaponIndex < 0 || kit <= 0) return false;
        const int kitIndex = SkinCatalog::FindKit(weaponIndex, kit);
        if (kitIndex < 0) return false;
        return SkinCatalog::KitAt(weaponIndex, kitIndex).legacy;
    }

    static void CallSetMeshMask(uintptr_t node, uint64_t mask) {
        if (!g_fnSetMeshMask || !IsUserPtr(node)) return;
        __try {
            using Fn = void(__fastcall*)(uintptr_t, uint64_t);
            reinterpret_cast<Fn>(g_fnSetMeshMask)(node, mask);
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
        }
    }

    static void CallUpdateComposite(uintptr_t self, bool value) {
        if (!g_fnUpdateComposite || !IsUserPtr(self)) return;
        __try {
            using Fn = void(__fastcall*)(uintptr_t, bool);
            reinterpret_cast<Fn>(g_fnUpdateComposite)(self, value);
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
        }
    }

    static void CallUpdateSkin(uintptr_t weapon, bool value) {
        if (!g_fnUpdateSkin || !IsUserPtr(weapon)) return;
        __try {
            using Fn = void(__fastcall*)(uintptr_t, bool);
            reinterpret_cast<Fn>(g_fnUpdateSkin)(weapon, value);
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
        }
    }

    static void CallRegenerateSkins() {
        if (!g_fnRegenerate) return;
        __try {
            using Fn = void(__fastcall*)();
            reinterpret_cast<Fn>(g_fnRegenerate)();
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
        }
    }

    static void CallOnDataChanged(uintptr_t weapon) {
        if (!g_fnOnDataChanged || !g_off.econReloadId || !IsUserPtr(weapon)) return;
        WriteU32(weapon + g_off.econReloadId, 0xFFFFFFFFu);
        __try {
            using Fn = void(__fastcall*)(uintptr_t, int);
            reinterpret_cast<Fn>(g_fnOnDataChanged)(weapon, 1);
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
        }
    }

    static void CallBuildMaterials(uintptr_t entity, uintptr_t itemView) {
        if (!g_fnBuildMaterials || !IsUserPtr(entity) || !IsUserPtr(itemView)) return;
        __try {
            using Fn = void(__fastcall*)(uintptr_t, uintptr_t, int, bool, uintptr_t);
            reinterpret_cast<Fn>(g_fnBuildMaterials)(entity, itemView, 0, true, 0);
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
        }
    }

    static uint32_t MurmurHash2Lower(const char* str, int len, uint32_t seed) {
        constexpr uint32_t m = 0x5BD1E995u;
        uint32_t h = seed ^ (uint32_t)len;
        int i = 0;
        int remaining = len;

        while (remaining >= 4) {
            uint32_t k = 0;
            for (int b = 0; b < 4; b++) {
                char c = str[i + b];
                if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
                k |= (uint32_t)(uint8_t)c << (8 * b);
            }
            k *= m;
            k ^= k >> 24;
            k *= m;
            h *= m;
            h ^= k;
            i += 4;
            remaining -= 4;
        }

        if (remaining >= 3) {
            char c = str[i + 2];
            if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
            h ^= (uint32_t)(uint8_t)c << 16;
        }
        if (remaining >= 2) {
            char c = str[i + 1];
            if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
            h ^= (uint32_t)(uint8_t)c << 8;
        }
        if (remaining >= 1) {
            char c = str[i];
            if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
            h ^= (uint32_t)(uint8_t)c;
            h *= m;
        }

        h ^= h >> 13;
        h *= m;
        h ^= h >> 15;
        return h;
    }

    static uint32_t MakeSubclassToken(int defIndex) {
        char buf[16] = {};
        snprintf(buf, sizeof(buf), "%d", defIndex);
        return MurmurHash2Lower(buf, (int)strlen(buf), 0x31415926);
    }

    static void CallSubclassRefresh(uintptr_t entity) {
        if (!g_fnSubclassRefresh || !IsUserPtr(entity)) return;
        __try {
            using Fn = void(__fastcall*)(uintptr_t);
            reinterpret_cast<Fn>(g_fnSubclassRefresh)(entity);
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
        }
    }

    static const char* CallModelPath(uintptr_t itemView) {
        if (!g_fnModelPath || !IsUserPtr(itemView)) return nullptr;
        __try {
            using Fn = const char* (__fastcall*)(uintptr_t);
            return reinterpret_cast<Fn>(g_fnModelPath)(itemView);
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
            return nullptr;
        }
    }

    static void CallSetModel(uintptr_t entity, const char* path) {
        if (!g_fnSetModel || !IsUserPtr(entity) || !path) return;
        if (!strstr(path, ".vmdl")) return;
        __try {
            using Fn = void(__fastcall*)(uintptr_t, const char*);
            reinterpret_cast<Fn>(g_fnSetModel)(entity, path);
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
        }
    }

    static void ApplyKnifeModel(uintptr_t weapon, uintptr_t itemView, int def, uintptr_t hud) {
        if (!IsUserPtr(weapon) || !g_off.subclassId) return;

        const uint32_t token = MakeSubclassToken(def);
        WriteU32(weapon + g_off.subclassId, token);
        CallSubclassRefresh(weapon);

        uint32_t vdata = 0;
        ReadU32(weapon + g_off.subclassId + 8, &vdata);

        const char* path = CallModelPath(itemView);
        const bool hasPath = path && path[0];
        if (hasPath) {
            CallSetModel(weapon, path);
            if (IsUserPtr(hud) && hud != weapon) CallSetModel(hud, path);
        }

        LogFile("[skins] knife model def=%d token=%08X vdata=%08X hud=0x%llX path=%s\n",
            def, token, vdata, (unsigned long long)hud, hasPath ? path : "(none)");
    }

    static const uint32_t kHudModelWeaponOffset = 0x1990;

    static uintptr_t FindHudModelWeapon(uintptr_t weapon, uintptr_t pawn) {
        if (weapon) {
            uint32_t handle = 0;
            if (ReadU32(weapon + kHudModelWeaponOffset, &handle) &&
                handle && handle != 0xFFFFFFFFu) {
                const uintptr_t hud = CombatShared::GetEntityByHandle(handle);
                if (IsUserPtr(hud)) {
                    const char* name = CombatShared::GetSchemaName(hud);
                    if (name && strstr(name, "C_CS2HudModelWeapon")) return hud;
                }
            }
        }

        const uint32_t armsOffset = SCHEMA("C_CSPlayerPawn", "m_hHudModelArms"_hash);
        const uint32_t ownerOffset = SCHEMA("CGameSceneNode", "m_pOwner"_hash);
        const uint32_t childOffset = SCHEMA("CGameSceneNode", "m_pChild"_hash);
        const uint32_t siblingOffset = SCHEMA("CGameSceneNode", "m_pNextSibling"_hash);
        if (!armsOffset || !ownerOffset || !childOffset || !siblingOffset) return 0;

        uint32_t armsHandle = 0;
        if (!ReadU32(pawn + armsOffset, &armsHandle) || !armsHandle) return 0;

        const uintptr_t arms = CombatShared::GetEntityByHandle(armsHandle);
        if (!IsUserPtr(arms)) return 0;

        uintptr_t armsNode = 0;
        if (!ReadPtr(arms + OffsetConfig::fields.m_pGameSceneNode, &armsNode)) return 0;

        uintptr_t child = 0;
        if (!ReadPtr(armsNode + childOffset, &child)) return 0;

        for (int i = 0; i < 64 && IsUserPtr(child); i++) {
            uintptr_t owner = 0;
            if (ReadPtr(child + ownerOffset, &owner) && IsUserPtr(owner)) {
                const char* name = CombatShared::GetSchemaName(owner);
                if (name && strstr(name, "C_CS2HudModelWeapon")) return owner;
            }
            if (!ReadPtr(child + siblingOffset, &child)) break;
        }

        return 0;
    }

    static uintptr_t g_hudCachedEntity = 0;
    static int g_hudCachedDef = -1;
    static uint32_t g_hudLastSync = 0;

    static void SyncHudWeapon(uintptr_t hud, uintptr_t weapon, int def, uint64_t mask, bool force) {
        if (!IsUserPtr(hud) || !IsUserPtr(weapon)) return;

        const DWORD now = GetTickCount();
        const bool changed = hud != g_hudCachedEntity || g_hudCachedDef != def;
        if (!changed && !force && (DWORD)(now - g_hudLastSync) < 500) return;

        g_hudCachedEntity = hud;
        g_hudCachedDef = def;
        g_hudLastSync = now;

        uintptr_t hudNode = 0;
        if (ReadPtr(hud + OffsetConfig::fields.m_pGameSceneNode, &hudNode) && IsUserPtr(hudNode)) {
            CallSetMeshMask(hudNode, mask);
        }

        CallBuildMaterials(hud, weapon + g_off.attrManager + g_off.item);

        if (changed) {
            LogFile("[skins] hud sync ent=0x%llX def=%d mask=%llu\n",
                (unsigned long long)hud, def, (unsigned long long)mask);
        }
    }

    static void RefreshWeapon(uintptr_t weapon, uintptr_t activeWeapon, uintptr_t pawn, bool legacy) {
        const uint64_t mask = legacy ? 2 : 1;

        CallOnDataChanged(weapon);

        if (weapon == activeWeapon) {
            const uintptr_t hud = FindHudModelWeapon(weapon, pawn);
            if (IsUserPtr(hud)) {
                SyncHudWeapon(hud, weapon, (int)ReadDefIndex(weapon), mask, true);
            }
        }

        uintptr_t weaponNode = 0;
        if (ReadPtr(weapon + OffsetConfig::fields.m_pGameSceneNode, &weaponNode) && IsUserPtr(weaponNode)) {
            CallSetMeshMask(weaponNode, mask);
        }

        uint32_t compositeCount = 0;
        uint32_t compositeAlt = 0;
        ReadU32(weapon + kCompositeOffset + 0x4B8, &compositeCount);
        ReadU32(weapon + kCompositeOffset + 0x4A0, &compositeAlt);
        if (compositeCount > 0 || compositeAlt > 0) {
            CallUpdateComposite(weapon + kCompositeOffset, true);
        }

        CallUpdateSkin(weapon, false);
    }

    static bool ApplyEntry(uintptr_t weapon, int def, int weaponIndex, const Entry& entry,
        uintptr_t activeWeapon, uintptr_t pawn) {
        Applied* applied = ClaimApplied(weapon);

        if (applied->hasSnapshot && def != applied->def && def != applied->targetDef) {
            *applied = Applied{};
            applied->entity = weapon;
        }

        if (!applied->hasSnapshot) {
            applied->def = def;
            applied->targetDef = def;
            SnapshotOriginals(weapon, *applied);
        }

        const bool isKnife = weaponIndex == SkinCatalog::FindWeapon(500);
        const int wantedDef = (isKnife && entry.model > 0 && KnifeCatalog::Find(entry.model))
            ? entry.model : applied->def;

        bool tokenStale = false;
        if (isKnife && entry.model > 0 && g_off.subclassId) {
            uint32_t liveToken = 0;
            if (ReadU32(weapon + g_off.subclassId, &liveToken)) {
                tokenStale = liveToken != MakeSubclassToken(wantedDef);
            }
        }
        const bool subclassChanged = isKnife && (applied->targetDef != wantedDef || tokenStale);

        const bool entryChanged =
            applied->kit != entry.kit ||
            applied->seed != entry.seed ||
            applied->targetDef != wantedDef ||
            fabsf(applied->wear - entry.wear) > 0.0001f;

        const bool valuesMatch = MatchesEntry(weapon, entry);
        const bool haveApplied = applied->lastApply != 0;
        if (valuesMatch && haveApplied && applied->targetDef == wantedDef && !tokenStale) {
            applied->active = true;
            applied->refreshed = true;
            return false;
        }

        const DWORD now = GetTickCount();
        const bool forced = entryChanged;
        if (!forced && haveApplied && (DWORD)(now - applied->lastApply) < kReapplyMs) {
            applied->active = true;
            return false;
        }

        const uintptr_t item = weapon + g_off.attrManager + g_off.item;

        WriteU32(item + g_off.itemIdHigh, 0xF0000000);
        WriteU32(item + g_off.itemIdLow, 0x10);
        WriteU32(item + g_off.accountId, g_accountId);
        WriteU8(item + g_off.initialized, 1);
        if (wantedDef != def) {
            WriteU16(item + g_off.defIndex, (uint16_t)wantedDef);
        }

        WriteU32(weapon + g_off.fallbackPaintKit, (uint32_t)entry.kit);
        WriteU32(weapon + g_off.fallbackSeed, (uint32_t)entry.seed);
        WriteF32(weapon + g_off.fallbackWear, entry.wear);
        WriteU32(item + g_off.quality, 3u);
        if (g_off.attrList && g_off.attributes) {
            WriteU32(item + g_off.attrList + g_off.attributes, 0u);
        }

        if (subclassChanged) {
            const uintptr_t hud = (weapon == activeWeapon) ? FindHudModelWeapon(weapon, pawn) : 0;
            ApplyKnifeModel(weapon, item, wantedDef, hud);
            if (IsUserPtr(hud)) CallSubclassRefresh(hud);
        }

        const bool legacy = LegacyForKit(weaponIndex, entry.kit);
        RefreshWeapon(weapon, activeWeapon, pawn, legacy);

        applied->active = true;
        applied->refreshed = true;
        applied->lastApply = now;
        applied->kit = entry.kit;
        applied->wear = entry.wear;
        applied->seed = entry.seed;
        applied->targetDef = wantedDef;

        uint32_t reloadId = 0;
        if (g_off.econReloadId) ReadU32(weapon + g_off.econReloadId, &reloadId);
        uint32_t matCount = 0;
        uint32_t matAlt = 0;
        ReadU32(weapon + kCompositeOffset + 0x4B8, &matCount);
        ReadU32(weapon + kCompositeOffset + 0x4A0, &matAlt);

        if (!forced) {
            uint32_t liveKit = 0;
            uint32_t liveSeed = 0;
            float liveWear = 0.0f;
            uint8_t liveInit = 0;
            ReadU32(weapon + g_off.fallbackPaintKit, &liveKit);
            ReadU32(weapon + g_off.fallbackSeed, &liveSeed);
            ReadF32(weapon + g_off.fallbackWear, &liveWear);
            ReadU8(weapon + g_off.attrManager + g_off.item + g_off.initialized, &liveInit);
            LogFile("[skins] reapply def=%d (%s) ent=0x%llX reset kit=%u/%.4f/%u init=%u\n",
                def, NameForDef(def), (unsigned long long)weapon,
                liveKit, liveWear, liveSeed, (unsigned)liveInit);
        }

        LogFile("[skins] apply def=%d (%s) ent=0x%llX kit=%d wear=%.4f seed=%d legacy=%d reloadId=%d mats=%u/%u\n",
            def, NameForDef(def), (unsigned long long)weapon,
            entry.kit, entry.wear, entry.seed,
            legacy ? 1 : 0, (int)reloadId, matCount, matAlt);

        return true;
    }

    static bool RevertEntry(uintptr_t weapon, int def, int weaponIndex,
        uintptr_t activeWeapon, uintptr_t pawn) {
        Applied* applied = ClaimApplied(weapon);
        if (!applied->hasSnapshot) return false;
        if (def != applied->def && def != applied->targetDef) {
            *applied = Applied{};
            applied->entity = weapon;
            return false;
        }
        if (MatchesOriginal(weapon, *applied)) {
            applied->active = false;
            applied->refreshed = false;
            applied->targetDef = applied->def;
            return false;
        }

        const uintptr_t item = weapon + g_off.attrManager + g_off.item;

        WriteU16(item + g_off.defIndex, applied->origDef);
        WriteU32(weapon + g_off.fallbackPaintKit, applied->origKit);
        WriteU32(weapon + g_off.fallbackSeed, applied->origSeed);
        WriteF32(weapon + g_off.fallbackWear, applied->origWear);
        WriteU32(item + g_off.itemIdHigh, applied->origIdHigh);
        WriteU32(item + g_off.itemIdLow, applied->origIdLow);
        WriteU32(item + g_off.accountId, applied->origAccount);
        WriteU32(item + g_off.quality, applied->origQuality);
        WriteU8(item + g_off.initialized, applied->origInitialized);
        if (g_off.attrList && g_off.attributes) {
            WriteU32(item + g_off.attrList + g_off.attributes, 0u);
        }

        if (weaponIndex == SkinCatalog::FindWeapon(500) && applied->targetDef != applied->def) {
            const uintptr_t hud = (weapon == activeWeapon) ? FindHudModelWeapon(weapon, pawn) : 0;
            ApplyKnifeModel(weapon, item, applied->origDef, hud);
            if (IsUserPtr(hud)) CallSubclassRefresh(hud);
        }

        applied->active = false;
        applied->refreshed = false;
        applied->kit = 0;
        applied->wear = 0.0f;
        applied->seed = 0;
        applied->targetDef = applied->def;

        RefreshWeapon(weapon, activeWeapon, pawn, LegacyForKit(weaponIndex, (int)applied->origKit));

        LogFile("[skins] revert def=%d (%s) ent=0x%llX\n", def, NameForDef(def), (unsigned long long)weapon);

        return true;
    }

    static bool HasActiveApplied() {
        for (int i = 0; i < 16; i++) {
            if (g_applied[i].active) return true;
        }
        return false;
    }

    static void LogWeaponProbe(uintptr_t weapon, int def, int index) {
        static uintptr_t loggedWeapon[8] = {};
        static int loggedDef[8] = {};
        static int loggedCount = 0;
        for (int i = 0; i < loggedCount; i++) {
            if (loggedWeapon[i] == weapon && loggedDef[i] == def) return;
        }
        if (loggedCount < 8) {
            loggedWeapon[loggedCount] = weapon;
            loggedDef[loggedCount] = def;
            loggedCount++;
        }

        uintptr_t subclassData = 0;
        uintptr_t node = 0;
        ReadPtr(weapon + OffsetConfig::fields.m_nSubclassID + 0x8, &subclassData);
        ReadPtr(weapon + OffsetConfig::fields.m_pGameSceneNode, &node);

        const uintptr_t item = weapon + g_off.attrManager + g_off.item;
        uint32_t idHigh = 0, idLow = 0, account = 0, kit = 0, seed = 0;
        uint8_t initialized = 0;
        float wear = 0.0f;
        ReadU32(item + g_off.itemIdHigh, &idHigh);
        ReadU32(item + g_off.itemIdLow, &idLow);
        ReadU32(item + g_off.accountId, &account);
        ReadU8(item + g_off.initialized, &initialized);
        ReadU32(weapon + g_off.fallbackPaintKit, &kit);
        ReadU32(weapon + g_off.fallbackSeed, &seed);
        ReadF32(weapon + g_off.fallbackWear, &wear);

        LogFile("[skins] probe def=%d idx=%d model=0x%llX node=0x%llX kit=%u seed=%u wear=%.4f "
            "idHigh=0x%X idLow=0x%X account=0x%X init=%u\n",
            def, index,
            (unsigned long long)subclassData, (unsigned long long)node,
            kit, seed, wear,
            idHigh, idLow, account, (unsigned)initialized);
    }

    static void OnFrameStage(int stage) {
        if (stage != 7) return;
        if (g_enabled == 0 && !HasActiveApplied()) return;
        if (!ResolveOffsets()) return;
        if (OffsetConfig::fields.m_pWeaponServices == 0) return;

        const uintptr_t pawn = CombatShared::GetLocalPawn();
        if (!IsUserPtr(pawn)) return;

        uint8_t localTeam = 0;
        const uint32_t teamOffset = SCHEMA("C_BaseEntity", "m_iTeamNum"_hash);
        if (teamOffset) ReadU8(pawn + teamOffset, &localTeam);
        const int team = localTeam == kTeamCT ? kTeamCT : kTeamT;

        if (g_trackedPawn != pawn) {
            g_trackedPawn = pawn;
            memset(g_applied, 0, sizeof(g_applied));
            g_vecPtrOffset = -1;
            g_vecSizeOffset = -1;
            g_lastActiveWeapon = 0;

            const uintptr_t controller = CombatShared::GetLocalController();
            uint32_t steamId = 0;
            if (IsUserPtr(controller) && OffsetConfig::fields.m_steamID) {
                ReadU32(controller + OffsetConfig::fields.m_steamID, &steamId);
            }
            g_accountId = steamId ? steamId : 1;
        }

        uintptr_t services = 0;
        if (!ReadPtr(pawn + OffsetConfig::fields.m_pWeaponServices, &services)) return;

        if (g_vecPtrOffset < 0) {
            if (!ProbeVectorLayout(services, &g_vecPtrOffset, &g_vecSizeOffset)) return;
        }

        uintptr_t list = 0;
        uint32_t count = 0;
        const uintptr_t base = services + g_off.myWeapons;
        if (!ReadPtr(base + g_vecPtrOffset, &list)) return;
        if (!ReadU32(base + g_vecSizeOffset, &count)) return;
        if (!IsUserPtr(list) || count == 0 || count > 64) return;

        uint32_t activeHandle = 0;
        ReadU32(services + g_off.activeWeapon, &activeHandle);
        uintptr_t activeWeapon = 0;
        if (activeHandle) activeWeapon = CombatShared::GetEntityByHandle(activeHandle);

        static bool g_loggedInventory = false;
        char inventory[192] = {};
        int inventoryLen = 0;
        const bool enabled = g_enabled != 0;
        bool changed = false;

        for (uint32_t i = 0; i < count; i++) {
            uint32_t handle = 0;
            if (!ReadU32(list + (uintptr_t)i * 4, &handle)) continue;
            if (!handle) continue;

            const uintptr_t weapon = CombatShared::GetEntityByHandle(handle);
            if (!IsUserPtr(weapon)) continue;

            const uint16_t def = ReadDefIndex(weapon);
            if (!def) continue;

            if (!g_loggedInventory && inventoryLen < (int)sizeof(inventory) - 8) {
                inventoryLen += snprintf(inventory + inventoryLen,
                    sizeof(inventory) - inventoryLen, "%d ", (int)def);
            }

            const int index = IndexForDefIndex((int)def);
            if (index < 0) continue;

            if (weapon == activeWeapon) LogWeaponProbe(weapon, (int)def, index);

            uintptr_t subclassData = 0;
            if (!ReadPtr(weapon + OffsetConfig::fields.m_nSubclassID + 0x8, &subclassData) ||
                !IsUserPtr(subclassData)) {
                continue;
            }

            const Entry entry = GetEntry(index, team);
            const int catalogTeam = SkinCatalog::WeaponAt(index).team;
            const bool teamOk = catalogTeam == 0 || catalogTeam == team;
            const bool hasContent = entry.kit > 0 || entry.model > 0;
            const bool owned = OwnedByLocal(weapon);
            if (enabled && teamOk && hasContent && owned) {
                if (ApplyEntry(weapon, (int)def, index, entry, activeWeapon, pawn)) changed = true;
            } else {
                if (!owned && hasContent) LogForeignOnce(weapon, (int)def);
                if (FindApplied(weapon) &&
                    RevertEntry(weapon, (int)def, index, activeWeapon, pawn)) changed = true;
            }
        }

        const bool activeChanged = activeWeapon != g_lastActiveWeapon;
        g_lastActiveWeapon = activeWeapon;

        if (enabled && IsUserPtr(activeWeapon) && OwnedByLocal(activeWeapon)) {
            const int activeDef = (int)ReadDefIndex(activeWeapon);
            const int activeIndex = IndexForDefIndex(activeDef);
            if (activeIndex >= 0) {
                const Entry activeEntry = GetEntry(activeIndex, team);
                if (activeEntry.kit > 0 || activeEntry.model > 0) {
                    const uintptr_t hud = FindHudModelWeapon(activeWeapon, pawn);
                    if (IsUserPtr(hud)) {
                        const bool isKnife = activeIndex == SkinCatalog::FindWeapon(500);
                        if (isKnife && activeEntry.model > 0) {
                            uint32_t hudToken = 0;
                            const bool tokenKnown =
                                g_off.subclassId && ReadU32(hud + g_off.subclassId, &hudToken);
                            if (!tokenKnown || hudToken != MakeSubclassToken(activeEntry.model)) {
                                ApplyKnifeModel(activeWeapon,
                                    activeWeapon + g_off.attrManager + g_off.item,
                                    activeEntry.model, hud);
                            }
                        }
                        SyncHudWeapon(hud, activeWeapon, activeDef,
                            LegacyForKit(activeIndex, activeEntry.kit) ? 2 : 1, activeChanged);
                        if (activeChanged) changed = true;
                    }
                }
            }
        }

        if (changed) CallRegenerateSkins();

        if (!g_loggedInventory) {
            g_loggedInventory = true;
            Log("[skins] local weapons: %s\n", inventory);
        }
    }

    static volatile LONG g_hookRegistered = 0;

    bool Register() {
        if (g_hookRegistered != 0) return true;
        if (!Skybox::AddFrameStageCallback(&OnFrameStage)) return false;
        InterlockedExchange(&g_hookRegistered, 1);
        return true;
    }

    bool GetWeaponListLayout(int* ptrOffset, int* sizeOffset) {
        if (g_vecPtrOffset < 0 || g_vecSizeOffset < 0) return false;
        if (ptrOffset) *ptrOffset = g_vecPtrOffset;
        if (sizeOffset) *sizeOffset = g_vecSizeOffset;
        return true;
    }
}