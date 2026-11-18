#include "pch.h"
#include "Gloves.h"
#include "GloveCatalog.h"
#include "core/diagnostics/Log.h"
#include "core/systems/schemas/Schemas.h"
#include "core/features/combat/CombatShared.h"
#include "core/features/visuals/skybox/Skybox.h"
#include "config/OffsetConfig.h"
#include "../../memory/PatternScan.h"
#include "../../math/hash.hpp"
#include <cstring>

namespace Gloves {

    static volatile LONG g_enabled = 1;
    static Entry g_entries[2] = { { 0, 0, 0.0f, 0 }, { 0, 0, 0.0f, 0 } };
    static volatile LONG g_revision = 1;

    static const int      kAttributeIndices[3] = { 6, 7, 8 };
    static const char* const kAttributeNames[3] = {
        "set item texture prefab",
        "set item texture seed",
        "set item texture wear"
    };

    static constexpr uint32_t kAttrCountOffset = 0x210;
    static constexpr uint32_t kAttrDataOffset = 0x218;
    static constexpr uint32_t kAttrStride = 0x48;
    static constexpr uint32_t kAttrDefOffset = 0x30;
    static constexpr uint32_t kAttrValueOffset = 0x34;
    static constexpr int      kMaxAttributeCount = 16384;
    static constexpr int      kPostDataUpdateIndex = 10;

    static constexpr uint64_t kFauxItemId = 0xf000000000000010ull;

    struct AttributeState {
        float value;
        bool  present;
    };

    struct Original {
        uint16_t defIndex;
        uint64_t itemId;
        uint32_t idHigh;
        uint32_t idLow;
        uint32_t accountId;
        uint8_t  restoreCustom;
        uint8_t  initialized;
        uint8_t  disallowSoc;
    };

    struct Offsets {
        uint32_t econGloves;
        uint32_t needReapply;
        uint32_t teamNum;
        uint32_t defIndex;
        uint32_t itemId;
        uint32_t itemIdHigh;
        uint32_t itemIdLow;
        uint32_t accountId;
        uint32_t restoreCustom;
        uint32_t initialized;
        uint32_t disallowSoc;
        bool     ready;
    };

    static Offsets g_off = {};
    static bool g_logged = false;

    static uintptr_t g_fnSetAttribute = 0;
    static uintptr_t g_fnRemoveAttribute = 0;
    static uintptr_t g_fnInvalidate = 0;
    static uintptr_t g_fnSetBodygroup = 0;

    static Original       g_original = {};
    static AttributeState g_originalAttributes[3] = {};
    static bool           g_originalCaptured = false;
    static bool           g_overridden = false;
    static uintptr_t      g_trackedPawn = 0;

    static int TeamSlot(int team) {
        return team == kTeamCT ? 1 : 0;
    }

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

    static bool ReadU8(uintptr_t addr, uint8_t* out) {
        __try {
            *out = *(uint8_t*)addr;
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

    static bool ReadU32(uintptr_t addr, uint32_t* out) {
        __try {
            *out = *(uint32_t*)addr;
            return true;
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
            return false;
        }
    }

    static bool ReadU64(uintptr_t addr, uint64_t* out) {
        __try {
            *out = *(uint64_t*)addr;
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

    static bool WriteU8(uintptr_t addr, uint8_t value) {
        __try {
            *(uint8_t*)addr = value;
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

    static bool WriteU32(uintptr_t addr, uint32_t value) {
        __try {
            *(uint32_t*)addr = value;
            return true;
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
            return false;
        }
    }

    static bool WriteU64(uintptr_t addr, uint64_t value) {
        __try {
            *(uint64_t*)addr = value;
            return true;
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
            return false;
        }
    }

    static uint32_t ValueBits(float value) {
        uint32_t bits = 0;
        memcpy(&bits, &value, sizeof(bits));
        return bits;
    }

    void Initialize() {
        g_entries[0] = Entry{ 0, 0, 0.0f, 0 };
        g_entries[1] = Entry{ 0, 0, 0.0f, 0 };
        g_original = Original{};
        memset(g_originalAttributes, 0, sizeof(g_originalAttributes));
        g_originalCaptured = false;
        g_overridden = false;
        g_trackedPawn = 0;

        Log("[gloves] catalog: %d models\n", GloveCatalog::Count());
    }

    void Shutdown() {
        g_entries[0] = Entry{ 0, 0, 0.0f, 0 };
        g_entries[1] = Entry{ 0, 0, 0.0f, 0 };
        g_originalCaptured = false;
        g_overridden = false;
        g_trackedPawn = 0;
    }

    bool IsEnabled() {
        return g_enabled != 0;
    }

    void SetEnabled(bool enabled) {
        InterlockedExchange(&g_enabled, enabled ? 1 : 0);
        InterlockedIncrement(&g_revision);
    }

    Entry GetEntry(int team) {
        return g_entries[TeamSlot(team)];
    }

    void SetModel(int team, int defIndex) {
        Entry& entry = g_entries[TeamSlot(team)];
        if (entry.model != defIndex) entry.kit = 0;
        entry.model = defIndex;
        InterlockedExchange(&g_enabled, 1);
        InterlockedIncrement(&g_revision);
    }

    void SetKit(int team, int paintKit) {
        g_entries[TeamSlot(team)].kit = paintKit;
        InterlockedExchange(&g_enabled, 1);
        InterlockedIncrement(&g_revision);
    }

    void SetWear(int team, float wear) {
        if (wear < 0.0f) wear = 0.0f;
        if (wear > 1.0f) wear = 1.0f;
        g_entries[TeamSlot(team)].wear = wear;
        InterlockedExchange(&g_enabled, 1);
        InterlockedIncrement(&g_revision);
    }

    void SetSeed(int team, int seed) {
        g_entries[TeamSlot(team)].seed = seed;
        InterlockedExchange(&g_enabled, 1);
        InterlockedIncrement(&g_revision);
    }

    void ResetEntry(int team) {
        g_entries[TeamSlot(team)] = Entry{ 0, 0, 0.0f, 0 };
        InterlockedExchange(&g_enabled, 1);
        InterlockedIncrement(&g_revision);
    }

    static uintptr_t FindFirst(const char* const* patterns, int count) {
        for (int i = 0; i < count; i++) {
            const uintptr_t address = Memory::FindPattern("client.dll", patterns[i]);
            if (address) return address;
        }
        return 0;
    }

    static bool ResolveOffsets() {
        if (g_off.ready) return true;

        g_off.econGloves = SCHEMA("C_CSPlayerPawn", "m_EconGloves"_hash);
        g_off.needReapply = SCHEMA("C_CSPlayerPawn", "m_bNeedToReApplyGloves"_hash);
        g_off.teamNum = SCHEMA("C_BaseEntity", "m_iTeamNum"_hash);
        g_off.defIndex = SCHEMA("C_EconItemView", "m_iItemDefinitionIndex"_hash);
        g_off.itemId = SCHEMA("C_EconItemView", "m_iItemID"_hash);
        g_off.itemIdHigh = SCHEMA("C_EconItemView", "m_iItemIDHigh"_hash);
        g_off.itemIdLow = SCHEMA("C_EconItemView", "m_iItemIDLow"_hash);
        g_off.accountId = SCHEMA("C_EconItemView", "m_iAccountID"_hash);
        g_off.restoreCustom = SCHEMA("C_EconItemView", "m_bRestoreCustomMaterialAfterPrecache"_hash);
        g_off.initialized = SCHEMA("C_EconItemView", "m_bInitialized"_hash);
        g_off.disallowSoc = SCHEMA("C_EconItemView", "m_bDisallowSOC"_hash);

        g_off.ready = g_off.econGloves && g_off.needReapply && g_off.teamNum &&
            g_off.defIndex && g_off.itemId && g_off.itemIdHigh && g_off.itemIdLow &&
            g_off.accountId && g_off.initialized;

        static const char* const kSetAttributePatterns[] = {
            "40 53 48 83 EC 20 48 8B D9 48 81 C1 08 02 00 00"
        };
        static const char* const kRemoveAttributePatterns[] = {
            "40 53 48 83 EC 20 48 63 81 ? ? ? ? 44 0F B7 CA"
        };
        static const char* const kInvalidatePatterns[] = {
            "48 89 5C 24 ? 48 89 74 24 ? 57 48 83 EC 20 48 8D B9 ? ? ? ? 48 8B F1"
        };
        static const char* const kSetBodygroupPatterns[] = {
            "85 D2 0F 88 ? ? ? ? 55 56 57"
        };

        if (!g_fnSetAttribute) g_fnSetAttribute = FindFirst(kSetAttributePatterns, 1);
        if (!g_fnRemoveAttribute) g_fnRemoveAttribute = FindFirst(kRemoveAttributePatterns, 1);
        if (!g_fnInvalidate) g_fnInvalidate = FindFirst(kInvalidatePatterns, 1);
        if (!g_fnSetBodygroup) g_fnSetBodygroup = FindFirst(kSetBodygroupPatterns, 1);

        if (!g_logged) {
            g_logged = true;
            Log("[gloves] offsets: econGloves=0x%X needReapply=0x%X team=0x%X def=0x%X itemId=0x%X idHigh=0x%X idLow=0x%X account=0x%X init=0x%X\n",
                g_off.econGloves, g_off.needReapply, g_off.teamNum, g_off.defIndex,
                g_off.itemId, g_off.itemIdHigh, g_off.itemIdLow, g_off.accountId,
                g_off.initialized);
            Log("[gloves] patterns: setAttribute=0x%llX removeAttribute=0x%llX invalidate=0x%llX setBodygroup=0x%llX\n",
                (unsigned long long)g_fnSetAttribute,
                (unsigned long long)g_fnRemoveAttribute,
                (unsigned long long)g_fnInvalidate,
                (unsigned long long)g_fnSetBodygroup);

            if (!g_fnSetAttribute) Log("[gloves] warning: setAttribute pattern not found\n");
            if (!g_fnRemoveAttribute) Log("[gloves] warning: removeAttribute pattern not found\n");
            if (!g_fnInvalidate) Log("[gloves] warning: invalidate pattern not found\n");
            if (!g_fnSetBodygroup) Log("[gloves] warning: setBodygroup pattern not found\n");
        }

        return g_off.ready && g_fnSetAttribute && g_fnRemoveAttribute && g_fnInvalidate;
    }

    static void CallSetAttribute(uintptr_t itemView, const char* name, float value) {
        if (!g_fnSetAttribute || !IsUserPtr(itemView) || !name) return;
        __try {
            using Fn = void(__fastcall*)(uintptr_t, const char*, float);
            reinterpret_cast<Fn>(g_fnSetAttribute)(itemView, name, value);
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
        }
    }

    static void CallRemoveAttribute(uintptr_t itemView, int definition) {
        if (!g_fnRemoveAttribute || !IsUserPtr(itemView)) return;
        __try {
            using Fn = void(__fastcall*)(uintptr_t, int);
            reinterpret_cast<Fn>(g_fnRemoveAttribute)(itemView, definition);
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
        }
    }

    static void CallInvalidate(uintptr_t itemView) {
        if (!g_fnInvalidate || !IsUserPtr(itemView)) return;
        __try {
            using Fn = void(__fastcall*)(uintptr_t);
            reinterpret_cast<Fn>(g_fnInvalidate)(itemView);
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
        }
    }

    static void CallSetBodygroup(uintptr_t entity, int group, int value) {
        if (!g_fnSetBodygroup || !IsUserPtr(entity)) return;
        __try {
            using Fn = void(__fastcall*)(uintptr_t, int, int);
            reinterpret_cast<Fn>(g_fnSetBodygroup)(entity, group, value);
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
        }
    }

    static void CallPostDataUpdate(uintptr_t pawn) {
        if (!IsUserPtr(pawn)) return;
        __try {
            uintptr_t vtable = 0;
            if (!ReadPtr(pawn, &vtable)) return;
            using Fn = void(__fastcall*)(uintptr_t, int);
            Fn fn = reinterpret_cast<Fn>(reinterpret_cast<uintptr_t*>(vtable)[kPostDataUpdateIndex]);
            if (fn) fn(pawn, 1);
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
        }
    }

    static bool ReadPaintAttributes(uintptr_t itemView, AttributeState (&attributes)[3]) {
        attributes[0] = AttributeState{};
        attributes[1] = AttributeState{};
        attributes[2] = AttributeState{};

        uint32_t rawCount = 0;
        if (!ReadU32(itemView + kAttrCountOffset, &rawCount)) return false;
        const int count = (int)rawCount;
        if (count < 0 || count > kMaxAttributeCount) return false;

        uintptr_t data = 0;
        ReadPtr(itemView + kAttrDataOffset, &data);
        if (count > 0 && !IsUserPtr(data)) return false;

        for (int i = 0; i < count; i++) {
            const uintptr_t attribute = data + (uintptr_t)i * kAttrStride;
            uint16_t definition = 0;
            if (!ReadU16(attribute + kAttrDefOffset, &definition)) continue;

            for (int slot = 0; slot < 3; slot++) {
                if (definition == (uint16_t)kAttributeIndices[slot] && !attributes[slot].present) {
                    ReadF32(attribute + kAttrValueOffset, &attributes[slot].value);
                    attributes[slot].present = true;
                    break;
                }
            }
        }

        return true;
    }

    static bool PaintAttributesMatch(uintptr_t itemView, const Entry& entry) {
        AttributeState attributes[3] = {};
        if (!ReadPaintAttributes(itemView, attributes)) return false;

        const float expected[3] = { (float)entry.kit, (float)entry.seed, entry.wear };
        for (int i = 0; i < 3; i++) {
            if (!attributes[i].present) return false;
            if (ValueBits(attributes[i].value) != ValueBits(expected[i])) return false;
        }

        return true;
    }

    static bool CaptureOriginal(uintptr_t itemView) {
        if (!ReadPaintAttributes(itemView, g_originalAttributes)) return false;
        if (!ReadU16(itemView + g_off.defIndex, &g_original.defIndex)) return false;
        if (!ReadU64(itemView + g_off.itemId, &g_original.itemId)) return false;

        g_original.idHigh = 0;
        g_original.idLow = 0;
        g_original.accountId = 0;
        g_original.restoreCustom = 0;
        g_original.initialized = 0;
        g_original.disallowSoc = 0;

        ReadU32(itemView + g_off.itemIdHigh, &g_original.idHigh);
        ReadU32(itemView + g_off.itemIdLow, &g_original.idLow);
        ReadU32(itemView + g_off.accountId, &g_original.accountId);
        if (g_off.restoreCustom) ReadU8(itemView + g_off.restoreCustom, &g_original.restoreCustom);
        ReadU8(itemView + g_off.initialized, &g_original.initialized);
        if (g_off.disallowSoc) ReadU8(itemView + g_off.disallowSoc, &g_original.disallowSoc);

        g_originalCaptured = true;
        return true;
    }

    static bool RestorePaintAttributes(uintptr_t itemView) {
        for (int slot = 0; slot < 3; slot++) {
            if (g_originalAttributes[slot].present) {
                CallSetAttribute(itemView, kAttributeNames[slot], g_originalAttributes[slot].value);
            }
            else {
                CallRemoveAttribute(itemView, kAttributeIndices[slot]);
            }
        }
        return true;
    }

    static void Refresh(uintptr_t pawn, uintptr_t itemView, int team) {
        CallInvalidate(itemView);

        if (g_off.needReapply) WriteU8(pawn + g_off.needReapply, 1);
        CallPostDataUpdate(pawn);

        CallSetBodygroup(pawn, 0, 1);
        CallSetBodygroup(pawn, team == kTeamT ? 0 : 1, 1);
    }

    static void Apply(uintptr_t pawn, uintptr_t itemView, int team, const Entry& entry, uint32_t accountId) {
        WriteU16(itemView + g_off.defIndex, (uint16_t)entry.model);
        WriteU64(itemView + g_off.itemId, kFauxItemId);
        WriteU32(itemView + g_off.itemIdHigh, (uint32_t)(kFauxItemId >> 32));
        WriteU32(itemView + g_off.itemIdLow, (uint32_t)(kFauxItemId & 0xFFFFFFFFull));
        WriteU32(itemView + g_off.accountId, accountId);
        if (g_off.restoreCustom) WriteU8(itemView + g_off.restoreCustom, 1);
        WriteU8(itemView + g_off.initialized, 1);
        if (g_off.disallowSoc) WriteU8(itemView + g_off.disallowSoc, 1);

        CallSetAttribute(itemView, kAttributeNames[0], (float)entry.kit);
        CallSetAttribute(itemView, kAttributeNames[1], (float)entry.seed);
        CallSetAttribute(itemView, kAttributeNames[2], entry.wear);

        g_overridden = true;
        Refresh(pawn, itemView, team);

        LogFile("[gloves] apply def=%d (%s) kit=%d wear=%.4f seed=%d\n",
            entry.model, GloveCatalog::Name(entry.model),
            entry.kit, entry.wear, entry.seed);
    }

    static void Restore(uintptr_t pawn, uintptr_t itemView, int team) {
        if (!g_originalCaptured) return;
        if (!RestorePaintAttributes(itemView)) return;

        WriteU16(itemView + g_off.defIndex, g_original.defIndex);
        WriteU64(itemView + g_off.itemId, g_original.itemId);
        WriteU32(itemView + g_off.itemIdHigh, g_original.idHigh);
        WriteU32(itemView + g_off.itemIdLow, g_original.idLow);
        WriteU32(itemView + g_off.accountId, g_original.accountId);
        if (g_off.restoreCustom) WriteU8(itemView + g_off.restoreCustom, g_original.restoreCustom);
        WriteU8(itemView + g_off.initialized, g_original.initialized);
        if (g_off.disallowSoc) WriteU8(itemView + g_off.disallowSoc, g_original.disallowSoc);

        Refresh(pawn, itemView, team);

        LogFile("[gloves] restore def=%d\n", (int)g_original.defIndex);

        g_original = Original{};
        memset(g_originalAttributes, 0, sizeof(g_originalAttributes));
        g_originalCaptured = false;
        g_overridden = false;
    }

    static void Reset() {
        g_original = Original{};
        memset(g_originalAttributes, 0, sizeof(g_originalAttributes));
        g_originalCaptured = false;
        g_overridden = false;
        g_trackedPawn = 0;
    }

    static uint32_t LocalAccountId() {
        const uintptr_t controller = CombatShared::GetLocalController();
        uint32_t steamId = 0;
        if (IsUserPtr(controller) && OffsetConfig::fields.m_steamID) {
            ReadU32(controller + OffsetConfig::fields.m_steamID, &steamId);
        }
        return steamId ? steamId : 1u;
    }

    static void OnFrameStage(int stage) {
        if (stage != 7) return;
        if (g_enabled == 0 && !g_overridden) return;
        if (!ResolveOffsets()) return;

        const uintptr_t pawn = CombatShared::GetLocalPawn();
        if (!IsUserPtr(pawn)) {
            Reset();
            return;
        }

        uint8_t localTeam = 0;
        if (!ReadU8(pawn + g_off.teamNum, &localTeam)) return;
        if (localTeam != kTeamT && localTeam != kTeamCT) return;
        const int team = localTeam;

        if (g_trackedPawn != pawn) {
            Reset();
            g_trackedPawn = pawn;
        }

        const uintptr_t itemView = pawn + g_off.econGloves;
        const Entry entry = g_enabled != 0 ? GetEntry(team) : Entry{ 0, 0, 0.0f, 0 };

        if (entry.model <= 0) {
            if (g_overridden) Restore(pawn, itemView, team);
            return;
        }

        if (!g_originalCaptured && !CaptureOriginal(itemView)) return;

        uint16_t currentDef = 0;
        uint64_t currentId = 0;
        uint8_t needsReapply = 0;
        ReadU16(itemView + g_off.defIndex, &currentDef);
        ReadU64(itemView + g_off.itemId, &currentId);
        if (g_off.needReapply) ReadU8(pawn + g_off.needReapply, &needsReapply);

        if (currentDef == (uint16_t)entry.model &&
            currentId == kFauxItemId &&
            PaintAttributesMatch(itemView, entry) &&
            !needsReapply) {
            return;
        }

        Apply(pawn, itemView, team, entry, LocalAccountId());
    }

    static volatile LONG g_hookRegistered = 0;

    bool Register() {
        if (g_hookRegistered != 0) return true;
        if (!Skybox::AddFrameStageCallback(&OnFrameStage)) return false;
        InterlockedExchange(&g_hookRegistered, 1);
        return true;
    }
}
