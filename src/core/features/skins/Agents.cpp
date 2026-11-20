#include "pch.h"
#include "Agents.h"
#include "AgentCatalog.h"
#include "Skins.h"
#include "core/diagnostics/Log.h"
#include "core/cvar/CVar.h"
#include "core/features/models/ModelResources.h"
#include "core/systems/schemas/Schemas.h"
#include "core/features/combat/CombatShared.h"
#include "core/features/models/ModelMount.h"
#include "core/features/visuals/skybox/Skybox.h"
#include "config/OffsetConfig.h"
#include "../../memory/PatternScan.h"
#include "../../math/hash.hpp"
#include <cstring>
#include <mutex>
#include <string>

namespace Agents {

    static volatile LONG g_enabled = 1;
    static int g_selected[2] = { 0, 0 };
    static volatile LONG g_revision = 1;

    static constexpr int kMaxModelName = 260;

    struct Offsets {
        uint32_t teamNum;
        uint32_t gameSceneNode;
        uint32_t modelState;
        uint32_t collision;
        uint32_t vecMins;
        uint32_t vecMaxs;
        uint32_t hModel;
        uint32_t modelName;
        uint32_t weaponServices;
        uint32_t myWeapons;
        uint32_t ownerEntity;
        bool     ready;
    };

    static Offsets g_off = {};
    static uintptr_t g_fnSetModelPath = 0;
    static uintptr_t g_fnSetPlayerModel = 0;
    static bool g_logged = false;
    static uint64_t g_lastApplyTick = 0;

    struct State {
        uintptr_t trackedPawn;
        uintptr_t appliedHandle;
        int       appliedDef;
        int       appliedTeam;
        int       applyAttempts;
        bool      overridden;
        bool      hasOriginal;
        char      originalModel[kMaxModelName];
        char      appliedModel[kMaxModelName];
    };

    static State g_state = {};
    static std::mutex g_customMutex;
    static std::string g_custom[2];
    static char g_missingPath[kMaxModelName] = {};
    static uint64_t g_missingSince = 0;

    static void ResetState();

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

    static bool WriteU32(uintptr_t addr, uint32_t value) {
        __try {
            *(uint32_t*)addr = value;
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

    void Initialize() {
        g_selected[0] = 0;
        g_selected[1] = 0;
        ResetState();
        Log("[agents] catalog: %d agents\n", AgentCatalog::Count());
    }

    void Shutdown() {
        g_selected[0] = 0;
        g_selected[1] = 0;
        ResetState();
    }

    bool IsEnabled() {
        return g_enabled != 0;
    }

    void SetEnabled(bool enabled) {
        InterlockedExchange(&g_enabled, enabled ? 1 : 0);
        InterlockedIncrement(&g_revision);
    }

    int GetDef(int team) {
        return g_selected[TeamSlot(team)];
    }

    void SetDef(int team, int defIndex) {
        g_selected[TeamSlot(team)] = defIndex;
        {
            std::lock_guard<std::mutex> lock(g_customMutex);
            g_custom[TeamSlot(team)].clear();
        }
        InterlockedExchange(&g_enabled, 1);
        InterlockedIncrement(&g_revision);
    }

    const char* CurrentName(int team) {
        return AgentCatalog::Name(g_selected[TeamSlot(team)]);
    }

    void SetCustomModel(int team, const char* path) {
        const int slot = TeamSlot(team);
        bool cleared = false;
        {
            std::lock_guard<std::mutex> lock(g_customMutex);
            g_custom[slot] = path ? path : "";
            cleared = g_custom[slot].empty();
        }
        if (cleared) {
            InterlockedIncrement(&g_revision);
            return;
        }
        g_selected[slot] = 0;
        InterlockedExchange(&g_enabled, 1);
        InterlockedIncrement(&g_revision);
    }

    bool GetCustomModel(int team, char* out, size_t capacity) {
        if (!out || capacity == 0) return false;
        out[0] = '\0';
        std::lock_guard<std::mutex> lock(g_customMutex);
        const std::string& value = g_custom[TeamSlot(team)];
        if (value.empty()) return false;
        const size_t length = value.size() < capacity - 1 ? value.size() : capacity - 1;
        memcpy(out, value.data(), length);
        out[length] = '\0';
        return true;
    }

    static void ResetState() {
        g_state.trackedPawn = 0;
        g_state.appliedHandle = 0;
        g_state.appliedDef = 0;
        g_state.appliedTeam = 0;
        g_state.applyAttempts = 0;
        g_state.overridden = false;
        g_state.hasOriginal = false;
        g_state.originalModel[0] = '\0';
        g_state.appliedModel[0] = '\0';
    }

    static uintptr_t ModelStateFor(uintptr_t pawn) {
        uintptr_t sceneNode = 0;
        if (!ReadPtr(pawn + g_off.gameSceneNode, &sceneNode)) return 0;
        return sceneNode + g_off.modelState;
    }

    static bool ReadModelName(uintptr_t modelState, char* out, size_t cap) {
        out[0] = '\0';
        uintptr_t namePtr = 0;
        if (!ReadPtr(modelState + g_off.modelName, &namePtr)) return false;
        __try {
            const char* src = reinterpret_cast<const char*>(namePtr);
            size_t i = 0;
            for (; i + 1 < cap && src[i]; i++) out[i] = src[i];
            out[i] = '\0';
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
            out[0] = '\0';
            return false;
        }
        return out[0] != '\0';
    }

    static bool ModelNameMatches(const char* actual, const char* requested) {
        if (!actual || !actual[0] || !requested || !requested[0]) return false;

        const size_t actualLen = strlen(actual);
        const size_t requestedLen = strlen(requested);
        if (requestedLen > actualLen) return false;

        const char* tail = actual + (actualLen - requestedLen);
        for (size_t i = 0; i < requestedLen; i++) {
            char a = tail[i];
            char b = requested[i];
            if (a >= 'A' && a <= 'Z') a = (char)(a - 'A' + 'a');
            if (b >= 'A' && b <= 'Z') b = (char)(b - 'A' + 'a');
            if (a != b) return false;
        }
        return true;
    }

    static bool ResolveOffsets() {
        if (g_off.ready) return true;

        g_off.teamNum = OffsetConfig::fields.m_iTeamNum;
        g_off.gameSceneNode = OffsetConfig::fields.m_pGameSceneNode;
        g_off.modelState = OffsetConfig::fields.m_modelState;
        g_off.vecMins = OffsetConfig::fields.m_vecMins;
        g_off.vecMaxs = OffsetConfig::fields.m_vecMaxs;
        g_off.weaponServices = OffsetConfig::fields.m_pWeaponServices;
        g_off.ownerEntity = OffsetConfig::fields.m_hOwnerEntity;

        g_off.collision = SCHEMA("C_BaseModelEntity", "m_Collision"_hash);
        g_off.hModel = SCHEMA("CModelState", "m_hModel"_hash);
        g_off.modelName = SCHEMA("CModelState", "m_ModelName"_hash);
        g_off.myWeapons = SCHEMA("CPlayer_WeaponServices", "m_hMyWeapons"_hash);

        static const char* const kPlayerModelPattern =
            "48 89 5C 24 08 57 48 83 EC 20 48 8B FA 48 8B D9 48 81 C1 30 0D 00 00";
        static const char* const kSetModelPathPattern =
            "40 53 48 83 EC 20 48 8B D9 4C 8B C2 48 8B 0D ? ? ? ?";

        if (!g_fnSetPlayerModel) {
            g_fnSetPlayerModel = Memory::FindPattern("client.dll", kPlayerModelPattern);
        }

        if (!g_fnSetModelPath) {
            const std::vector<uintptr_t> matches =
                Memory::FindAllPatterns("client.dll", kSetModelPathPattern);
            for (const uintptr_t candidate : matches) {
                uint8_t lead = 0;
                uint8_t lea = 0;
                uint8_t rsp = 0;
                if (!ReadU8(candidate + 0x13, &lead) ||
                    !ReadU8(candidate + 0x14, &lea) ||
                    !ReadU8(candidate + 0x15, &rsp)) continue;
                if (lead == 0x48 && lea == 0x8D && rsp == 0x54) {
                    g_fnSetModelPath = candidate;
                    break;
                }
            }
        }

        g_off.ready = g_off.teamNum && g_off.gameSceneNode && g_off.modelState &&
            g_off.collision && g_off.vecMins && g_off.vecMaxs && g_off.hModel &&
            g_off.modelName && g_off.weaponServices && g_off.myWeapons && g_off.ownerEntity &&
            (g_fnSetModelPath != 0 || g_fnSetPlayerModel != 0);

        if (!g_logged) {
            g_logged = true;
            Log("[agents] offsets: team=0x%X gsn=0x%X modelState=0x%X collision=0x%X mins=0x%X maxs=0x%X hModel=0x%X name=0x%X weapons=0x%X myWeapons=0x%X owner=0x%X\n",
                g_off.teamNum, g_off.gameSceneNode, g_off.modelState, g_off.collision,
                g_off.vecMins, g_off.vecMaxs, g_off.hModel, g_off.modelName,
                g_off.weaponServices, g_off.myWeapons, g_off.ownerEntity);
            Log("[agents] patterns: setModelPath=0x%llX setPlayerModel=0x%llX\n",
                (unsigned long long)g_fnSetModelPath,
                (unsigned long long)g_fnSetPlayerModel);

            if (!g_fnSetModelPath) Log("[agents] warning: setModelPath pattern not found\n");
            if (!g_fnSetPlayerModel) Log("[agents] warning: setPlayerModel pattern not found\n");
            if (!g_off.collision) Log("[agents] warning: m_Collision schema not found\n");
            if (!g_off.hModel) Log("[agents] warning: m_hModel schema not found\n");
            if (!g_off.modelName) Log("[agents] warning: m_ModelName schema not found\n");
        }

        return g_off.ready;
    }

    static void CallSetModel(uintptr_t pawn, const char* path) {
        if (!IsUserPtr(pawn) || !path || !path[0]) return;
        __try {
            using Fn = void(__fastcall*)(uintptr_t, const char*);
            if (g_fnSetModelPath) {
                reinterpret_cast<Fn>(g_fnSetModelPath)(pawn, path);
                return;
            }
            if (g_fnSetPlayerModel) {
                reinterpret_cast<Fn>(g_fnSetPlayerModel)(pawn, path);
            }
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
        }
    }

    static void CycleWeaponOwners(uintptr_t pawn) {
        if (!IsUserPtr(pawn)) return;

        int ptrOffset = 0;
        int sizeOffset = 0;
        if (!Skins::GetWeaponListLayout(&ptrOffset, &sizeOffset)) return;

        uintptr_t services = 0;
        if (!ReadPtr(pawn + g_off.weaponServices, &services)) return;

        const uintptr_t base = services + g_off.myWeapons;
        uint32_t count = 0;
        uintptr_t data = 0;
        if (!ReadPtr(base + ptrOffset, &data)) return;
        if (!ReadU32(base + sizeOffset, &count)) return;
        if (!IsUserPtr(data) || count == 0 || count > 64) return;

        for (uint32_t i = 0; i < count; i++) {
            uint32_t handle = 0;
            if (!ReadU32(data + (uintptr_t)i * 4, &handle)) continue;
            if (handle == 0xFFFFFFFFu || handle == 0) continue;

            const uintptr_t weapon = CombatShared::GetEntityByHandle(handle);
            if (!IsUserPtr(weapon)) continue;

            uint32_t saved = 0;
            if (!ReadU32(weapon + g_off.ownerEntity, &saved)) continue;

            WriteU32(weapon + g_off.ownerEntity, 0xFFFFFFFFu);
            WriteU32(weapon + g_off.ownerEntity, saved);
        }
    }

    static bool CaptureOriginal(uintptr_t pawn) {
        const uintptr_t modelState = ModelStateFor(pawn);
        if (!modelState) return false;

        if (!ReadModelName(modelState, g_state.originalModel, kMaxModelName)) return false;

        g_state.hasOriginal = true;
        return true;
    }

    static void Apply(uintptr_t pawn, const char* model, const char* name, int key, int team) {
        static bool s_controlTested = false;
        if (key == -1 && !s_controlTested && g_state.hasOriginal && g_state.originalModel[0] != '\0') {
            s_controlTested = true;
            CallSetModel(pawn, g_state.originalModel);

            uint64_t controlHandle = 0;
            char controlName[kMaxModelName] = {};
            const uintptr_t controlState = ModelStateFor(pawn);
            if (controlState) {
                ReadU64(controlState + g_off.hModel, &controlHandle);
                ReadModelName(controlState, controlName, kMaxModelName);
            }
            LogFile("[agents] control vanilla=%s actual=%s handle=0x%llX\n",
                g_state.originalModel, controlName, (unsigned long long)controlHandle);
        }

        if (key == -1) {
            unsigned long long binding = 0;
            const bool loaded = ModelResources::Load(model, &binding);
            LogFile("[agents]   resource=%s binding=0x%llX\n",
                loaded ? "ok" : "FAILED", binding);
        }

        CallSetModel(pawn, model);

        if (g_off.collision) {
            WriteF32(pawn + g_off.collision + g_off.vecMins + 0, -16.0f);
            WriteF32(pawn + g_off.collision + g_off.vecMins + 4, -16.0f);
            WriteF32(pawn + g_off.collision + g_off.vecMins + 8, 0.0f);
            WriteF32(pawn + g_off.collision + g_off.vecMaxs + 0, 16.0f);
            WriteF32(pawn + g_off.collision + g_off.vecMaxs + 4, 16.0f);
            WriteF32(pawn + g_off.collision + g_off.vecMaxs + 8, 72.0f);
        }

        CycleWeaponOwners(pawn);

        const uintptr_t modelState = ModelStateFor(pawn);
        uint64_t handle = 0;
        char currentName[kMaxModelName];
        currentName[0] = '\0';
        if (modelState) {
            ReadU64(modelState + g_off.hModel, &handle);
            ReadModelName(modelState, currentName, kMaxModelName);
        }
        g_state.appliedHandle = (uintptr_t)handle;

        g_state.appliedDef = key;
        g_state.appliedTeam = team;
        g_state.overridden = true;
        const size_t modelLength = strlen(model);
        const size_t copyLength = modelLength < kMaxModelName - 1 ? modelLength : kMaxModelName - 1;
        memcpy(g_state.appliedModel, model, copyLength);
        g_state.appliedModel[copyLength] = '\0';
        g_lastApplyTick = GetTickCount64();

        LogFile("[agents] apply key=%d (%s) team=%d\n", key, name, team);
        LogFile("[agents]   requested=%s\n", model);
        LogFile("[agents]   asset=%s\n", ModelMount::AssetExists(model) ? "present" : "MISSING");
        LogFile("[agents]   pure=%d\n", CVar::GetInt("sv_pure", -1));
        LogFile("[agents]   actual=%s handle=0x%llX\n", currentName,
            (unsigned long long)handle);
    }

    static void Restore(uintptr_t pawn) {
        if (g_state.overridden && g_state.hasOriginal && g_state.originalModel[0] != '\0') {
            CallSetModel(pawn, g_state.originalModel);
            CycleWeaponOwners(pawn);
            Log("[agents] restore model=%s\n", g_state.originalModel);
        }

        ResetState();
    }

    static void OnFrameStage(int stage) {
        if (stage != 7) return;
        if (g_enabled == 0 && !g_state.overridden) return;
        if (!ResolveOffsets()) return;

        const uintptr_t pawn = CombatShared::GetLocalPawn();
        if (!IsUserPtr(pawn)) {
            ResetState();
            return;
        }

        uint8_t localTeam = 0;
        if (!ReadU8(pawn + g_off.teamNum, &localTeam)) return;
        if (localTeam != kTeamT && localTeam != kTeamCT) return;
        const int team = localTeam;

        if (g_state.trackedPawn != pawn) {
            ResetState();
            g_state.trackedPawn = pawn;
        }

        char custom[kMaxModelName] = {};
        GetCustomModel(team, custom, kMaxModelName);
        bool useCustom = custom[0] != '\0' && g_enabled != 0;

        if (useCustom && !ModelMount::AssetExists(custom)) {
            if (strcmp(g_missingPath, custom) != 0) {
                snprintf(g_missingPath, sizeof(g_missingPath), "%s", custom);
                g_missingSince = GetTickCount64();
                Log("[agents] waiting for model file: %s\n", custom);
                return;
            }
            if (GetTickCount64() - g_missingSince < 15000) return;
            Log("[agents] model file missing, using agent instead: %s\n", custom);
            useCustom = false;
        }
        else {
            g_missingPath[0] = '\0';
            g_missingSince = 0;
        }

        const int def = (!useCustom && g_enabled != 0) ? GetDef(team) : 0;
        const int agentIndex = def > 0 ? AgentCatalog::Find(def) : -1;

        if (!useCustom && agentIndex < 0) {
            if (g_state.overridden) Restore(pawn);
            return;
        }

        const AgentCatalog::Agent* agent = agentIndex >= 0 ? &AgentCatalog::At(agentIndex) : nullptr;
        const char* target = useCustom ? custom : agent->model;
        const char* label = useCustom ? "custom" : agent->name;
        const int key = useCustom ? -1 : def;

        if (!g_state.overridden) {
            if (!g_state.hasOriginal && !CaptureOriginal(pawn)) return;
        }

        const uintptr_t modelState = ModelStateFor(pawn);
        if (!modelState) return;

        char currentName[kMaxModelName];
        currentName[0] = '\0';
        ReadModelName(modelState, currentName, kMaxModelName);
        uint64_t currentHandle = 0;
        ReadU64(modelState + g_off.hModel, &currentHandle);

        const bool selectionMatches = g_state.appliedModel[0] != '\0' &&
            _stricmp(g_state.appliedModel, target) == 0;
        const bool teamMatches = (g_state.appliedTeam == team);
        const bool nameMatches = ModelNameMatches(currentName, target);

        if (g_state.overridden && selectionMatches && teamMatches && nameMatches) {
            g_state.applyAttempts = 0;
            if (currentHandle == 0 && GetTickCount64() - g_lastApplyTick > 3000) {
                Log("[agents] warning: model name set but handle is null (%s)\n", target);
                g_lastApplyTick = GetTickCount64();
            }
            return;
        }

        if (g_state.overridden && !teamMatches) {
            g_state.hasOriginal = false;
            if (!CaptureOriginal(pawn)) return;
        }

        const DWORD applyInterval = useCustom ? 500u : 200u;
        if (GetTickCount64() - g_lastApplyTick < applyInterval) return;

        const int maxAttempts = useCustom ? 24 : 5;

        if (selectionMatches && teamMatches) {
            g_state.applyAttempts++;
            if (g_state.applyAttempts > maxAttempts) {
                if (g_state.applyAttempts == maxAttempts + 1) {
                    Log("[agents] warning: model did not stick after %d tries\n", maxAttempts);
                    Log("[agents]   requested=%s\n", target);
                    Log("[agents]   actual=%s handle=0x%llX\n", currentName,
                        (unsigned long long)currentHandle);
                }
                return;
            }
        }
        else {
            g_state.applyAttempts = 1;
        }

        Apply(pawn, target, label, key, team);
    }

    static volatile LONG g_hookRegistered = 0;

    bool Register() {
        if (g_hookRegistered != 0) return true;
        if (!Skybox::AddFrameStageCallback(&OnFrameStage)) return false;
        InterlockedExchange(&g_hookRegistered, 1);
        return true;
    }
}
