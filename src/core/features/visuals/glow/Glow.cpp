#include "pch.h"
#include "Glow.h"
#include "../../../../config/OffsetConfig.h"
#include "../../../hooks/InlineHook.h"
#include "../../../memory/PatternScan.h"
#include "../../combat/CombatShared.h"
#include "../../../diagnostics/Log.h"
#include "../../../diagnostics/Perf.h"
#include "../../../math/hash.hpp"
#include "../thirdperson/ThirdPerson.h"

namespace Glow {

    struct TargetCfg {
        volatile LONG enabled = 0;
        float color[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
    };

    static TargetCfg g_targets[(int)Target::Count];
    static volatile LONG g_active = 0;

    static InlineHook g_isGlowingHook;
    static InlineHook g_getColorHook;
    static bool(__fastcall* g_isGlowingOriginal)(void*) = nullptr;
    static void(__fastcall* g_getColorOriginal)(void*, float*) = nullptr;

    static constexpr int32_t kGlowType = 2;
    static constexpr uintptr_t kGlowTypeOffset = 0x30;
    static constexpr uintptr_t kGlowColorOffset = 0x40;
    static constexpr uintptr_t kGlowFlagOffset = 0x51;

    static int ClampTarget(Target target) {
        const int index = (int)target;
        if (index < 0 || index >= (int)Target::Count) return 0;
        return index;
    }

    static bool ValidPtr(uintptr_t p) {
        return p >= 0x10000 && p < 0x00007FFFFFFFFFFFULL;
    }

    template <typename T>
    static T SafeRead(uintptr_t address) {
        T out{};
        __try { out = *reinterpret_cast<T*>(address); }
        __except (EXCEPTION_EXECUTE_HANDLER) { out = T{}; }
        return out;
    }

    template <typename T>
    static bool SafeWrite(uintptr_t address, T value) {
        __try { *reinterpret_cast<T*>(address) = value; return true; }
        __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    }

    static uint32_t PackColor(const float color[4]) {
        const uint32_t r = (uint32_t)(color[0] <= 0.0f ? 0.0f : (color[0] >= 1.0f ? 1.0f : color[0]) * 255.0f + 0.5f);
        const uint32_t g = (uint32_t)(color[1] <= 0.0f ? 0.0f : (color[1] >= 1.0f ? 1.0f : color[1]) * 255.0f + 0.5f);
        const uint32_t b = (uint32_t)(color[2] <= 0.0f ? 0.0f : (color[2] >= 1.0f ? 1.0f : color[2]) * 255.0f + 0.5f);
        const uint32_t a = (uint32_t)(color[3] <= 0.0f ? 0.0f : (color[3] >= 1.0f ? 1.0f : color[3]) * 255.0f + 0.5f);
        return r | (g << 8) | (b << 16) | (a << 24);
    }

    static void ApplyFields(uintptr_t glowProperty, const TargetCfg& cfg) {
        SafeWrite<int32_t>(glowProperty + kGlowTypeOffset, kGlowType);
        SafeWrite<uint32_t>(glowProperty + kGlowColorOffset, PackColor(cfg.color));
        SafeWrite<uint8_t>(glowProperty + kGlowFlagOffset, 1);
    }

    static void ClearFields(uintptr_t glowProperty) {
        if (SafeRead<int32_t>(glowProperty + kGlowTypeOffset) != kGlowType) return;
        SafeWrite<uint8_t>(glowProperty + kGlowFlagOffset, 0);
    }

    static uintptr_t ResolveCallTarget(uintptr_t callAddress) {
        if (!callAddress) return 0;
        int32_t rel = 0;
        __try { rel = *reinterpret_cast<int32_t*>(callAddress + 1); }
        __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
        return callAddress + 5 + (intptr_t)rel;
    }

    static void LogGlowOnce(Target target) {
        static volatile LONG logged[(int)Target::Count] = {};
        const int index = ClampTarget(target);
        if (InterlockedExchange(&logged[index], 1) == 0) {
            Log("[Lavender] Glow: %s applied\n", TargetName(target));
        }
    }

    static bool ResolveTarget(uintptr_t glowProperty, Target& out) {
        Perf::Scope scopeGlow(Perf::Slot::Glow);

        if (!ValidPtr(glowProperty)) return false;

        const uintptr_t owner = SafeRead<uintptr_t>(glowProperty + 0x18);
        if (!ValidPtr(owner)) return false;

        const char* schemaName = CombatShared::GetSchemaName(owner);
        if (!schemaName || !schemaName[0]) return false;

        const uint32_t schemaHash = fnv1a::runtime_hash(schemaName);
        if (schemaHash != "C_CSPlayerPawn"_hash) {
            const CombatShared::ItemGroup group = CombatShared::GetItemGroupFromSchema(schemaHash);
            if (group == CombatShared::ItemGroup::None) return false;
            out = (Target)((int)Target::ItemPistol + (int)group);
            return true;
        }

        const uintptr_t localPawn = CombatShared::GetLocalPawn();
        const int localTeam = ValidPtr(localPawn)
            ? SafeRead<int>(localPawn + OffsetConfig::fields.m_iTeamNum) : 0;
        const int team = SafeRead<int>(owner + OffsetConfig::fields.m_iTeamNum);
        const int health = SafeRead<int>(owner + OffsetConfig::fields.m_iHealth);

        const bool isLocal = ValidPtr(localPawn) && owner == localPawn;
        const bool isEnemy = localTeam == 0 || team != localTeam;
        const bool isDead = health <= 0;

        if (isDead) {
            out = isLocal ? Target::LocalRagdoll
                : (isEnemy ? Target::EnemyRagdoll : Target::TeamRagdoll);
        }
        else if (isLocal) {
            if (!ThirdPerson::IsEnabled()) {
                static volatile LONG loggedThirdPerson = 0;
                if (InterlockedExchange(&loggedThirdPerson, 1) == 0) {
                    LogFile("[Lavender] Glow: local needs third person\n");
                }
                return false;
            }
            out = Target::Local;
        }
        else {
            out = isEnemy ? Target::Enemy : Target::Team;
        }

        return true;
    }

    static bool __fastcall IsGlowingDetour(void* glowProperty) {
        if (!glowProperty) {
            return g_isGlowingOriginal ? g_isGlowingOriginal(glowProperty) : false;
        }

        const uintptr_t property = (uintptr_t)glowProperty;

        __try {
            Target target;
            if (ResolveTarget(property, target)) {
                if (IsEnabled(target)) {
                    ApplyFields(property, g_targets[(int)target]);
                    LogGlowOnce(target);
                    return true;
                }
                ClearFields(property);
            }
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
        }

        return g_isGlowingOriginal ? g_isGlowingOriginal(glowProperty) : false;
    }

    static void __fastcall GetGlowColorDetour(void* glowProperty, float* color) {
        if (glowProperty && color) {
            __try {
                Target target;
                if (ResolveTarget((uintptr_t)glowProperty, target) && IsEnabled(target)) {
                    const TargetCfg& cfg = g_targets[(int)target];
                    color[0] = cfg.color[0];
                    color[1] = cfg.color[1];
                    color[2] = cfg.color[2];
                    color[3] = cfg.color[3];
                    return;
                }
            }
            __except (EXCEPTION_EXECUTE_HANDLER) {
            }
        }

        if (g_getColorOriginal) {
            g_getColorOriginal(glowProperty, color);
        }
        else if (color) {
            color[0] = 0.0f;
            color[1] = 0.0f;
            color[2] = 0.0f;
            color[3] = 0.0f;
        }
    }

    static void InitDefaults() {
        for (int t = 0; t < (int)Target::Count; t++) {
            g_targets[t].enabled = 0;
            g_targets[t].color[0] = 1.0f;
            g_targets[t].color[1] = 1.0f;
            g_targets[t].color[2] = 1.0f;
            g_targets[t].color[3] = 1.0f;
        }

        TargetCfg& enemy = g_targets[(int)Target::Enemy];
        enemy.color[0] = 1.00f;
        enemy.color[1] = 0.38f;
        enemy.color[2] = 0.38f;
        enemy.color[3] = 1.00f;

        TargetCfg& team = g_targets[(int)Target::Team];
        team.color[0] = 0.38f;
        team.color[1] = 0.68f;
        team.color[2] = 1.00f;
        team.color[3] = 1.00f;

        TargetCfg& local = g_targets[(int)Target::Local];
        local.color[0] = 0.85f;
        local.color[1] = 0.85f;
        local.color[2] = 0.85f;
        local.color[3] = 1.00f;

        for (int t = (int)Target::EnemyRagdoll; t < (int)Target::Count; t++) {
            g_targets[t].color[0] = 0.90f;
            g_targets[t].color[1] = 0.90f;
            g_targets[t].color[2] = 0.90f;
            g_targets[t].color[3] = 1.00f;
        }
    }

    bool Initialize() {
        if (g_active) return true;

        InitDefaults();

        static const char* kIsGlowingPattern =
            "00 00 48 8B EA 48 8B F9 E8 ? ? ? ? 45 33 F6 84 C0";
        static const char* kGetGlowColorPattern =
            "E8 ? ? ? ? F3 0F 10 BE ? ? ? ? 48 8B CF";

        const uintptr_t isGlowingMatch = Memory::FindPattern("client.dll", kIsGlowingPattern);
        const uintptr_t getColorMatch = Memory::FindPattern("client.dll", kGetGlowColorPattern);
        if (!isGlowingMatch || !getColorMatch) return false;

        const uintptr_t isGlowingFn = ResolveCallTarget(isGlowingMatch + 8);
        const uintptr_t getColorFn = ResolveCallTarget(getColorMatch);
        if (!isGlowingFn || !getColorFn) return false;

        if (!g_isGlowingHook.Install((void*)isGlowingFn, (void*)&IsGlowingDetour)) return false;
        g_isGlowingOriginal = g_isGlowingHook.CallOriginal<bool(__fastcall*)(void*)>();

        if (!g_getColorHook.Install((void*)getColorFn, (void*)&GetGlowColorDetour)) {
            g_isGlowingHook.Remove();
            g_isGlowingOriginal = nullptr;
            return false;
        }
        g_getColorOriginal = g_getColorHook.CallOriginal<void(__fastcall*)(void*, float*)>();

        InterlockedExchange(&g_active, 1);
        return true;
    }

    void Shutdown() {
        InterlockedExchange(&g_active, 0);
        g_getColorHook.Remove();
        g_isGlowingHook.Remove();
        g_getColorOriginal = nullptr;
        g_isGlowingOriginal = nullptr;
    }

    bool IsHookActive() {
        return g_active != 0;
    }

    bool IsEnabled(Target target) {
        return g_targets[ClampTarget(target)].enabled != 0;
    }

    void SetEnabled(Target target, bool enabled) {
        InterlockedExchange(&g_targets[ClampTarget(target)].enabled, enabled ? 1 : 0);
    }

    float* GetColor(Target target) {
        return g_targets[ClampTarget(target)].color;
    }

    void SetColor(Target target, const float color[4]) {
        float* dst = g_targets[ClampTarget(target)].color;
        dst[0] = color[0];
        dst[1] = color[1];
        dst[2] = color[2];
        dst[3] = color[3];
    }

    const char* TargetName(Target target) {
        switch (ClampTarget(target)) {
        case (int)Target::Enemy: return "Enemy";
        case (int)Target::Team: return "Team";
        case (int)Target::Local: return "Local";
        case (int)Target::EnemyRagdoll: return "Enemy ragdoll";
        case (int)Target::TeamRagdoll: return "Team ragdoll";
        case (int)Target::LocalRagdoll: return "Local ragdoll";
        case (int)Target::ItemPistol: return "Pistol";
        case (int)Target::ItemSmg: return "SMG";
        case (int)Target::ItemRifle: return "Rifle";
        case (int)Target::ItemShotgun: return "Shotgun";
        case (int)Target::ItemSniper: return "Sniper";
        case (int)Target::ItemOther: return "Other";
        default: return "Enemy";
        }
    }
}