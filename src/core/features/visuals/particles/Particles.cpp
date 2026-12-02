#include "pch.h"
#include "Particles.h"
#include "ParticleResources.h"
#include "../../../diagnostics/Log.h"
#include "../../../interfaces/InterfaceManager.h"
#include "../../../memory/PatternScan.h"
#include "../../../../config/OffsetConfig.h"

namespace Particles {

    namespace {

        struct PathBuffer {
            uint32_t unknown1;
            uint32_t unknown2;
            uint8_t data[0xc8];
            uintptr_t unknown3;
            uintptr_t unknown4;
        };

        using InitPathBufferFn = void(__fastcall*)(void* buffer, const char* path);
        using ResourceLoadFn = void(__fastcall*)(uintptr_t resourceSystem, void* buffer, const char* name);
        using CreateEffectFn = void(__fastcall*)(uintptr_t manager, int* effectIndex, const char* path,
            int count, int64_t a5, int64_t a6, int64_t a7, int a8);
        using SetControlPointFn = bool(__fastcall*)(uintptr_t manager, int effectIndex, int controlPoint,
            const void* value, int a5);
        using SetEntityBindingFn = bool(__fastcall*)(uintptr_t manager, int effectIndex, int controlPoint,
            uintptr_t entity, int a5, void* a6, const void* defaultPos, int a8, int64_t a9);
        using DestroyEffectFn = void(__fastcall*)(uintptr_t manager, int effectIndex, bool a3, bool a4);

        static uintptr_t g_managerAddr = 0;
        static uintptr_t g_resourceSystem = 0;

        static InitPathBufferFn g_initPathBuffer = nullptr;
        static ResourceLoadFn   g_resourceLoad = nullptr;
        static CreateEffectFn   g_createEffect = nullptr;
        static SetControlPointFn g_setControlPoint = nullptr;
        static SetEntityBindingFn g_setEntityBinding = nullptr;
        static DestroyEffectFn  g_destroyEffect = nullptr;

        static uintptr_t ReadPtr(uintptr_t address) {
            __try {
                return *reinterpret_cast<uintptr_t*>(address);
            }
            __except (EXCEPTION_EXECUTE_HANDLER) {
                return 0;
            }
        }

        static bool ValidPtr(uintptr_t p) {
            return p >= 0x10000 && p < 0x00007FFFFFFFFFFFULL;
        }

        static bool LevelPresent() {
            static bool s_mapSeen = false;

            if (!OffsetConfig::globals.dwGlobalVars) return !s_mapSeen;

            const uintptr_t globalVars = ReadPtr(OffsetConfig::globals.dwGlobalVars);
            if (!ValidPtr(globalVars)) return !s_mapSeen;

            const uint32_t offsets[2] = { 0x188, 0x180 };
            for (int i = 0; i < 2; ++i) {
                const uintptr_t text = ReadPtr(globalVars + offsets[i]);
                if (!ValidPtr(text)) continue;

                char first = 0;
                __try { first = *reinterpret_cast<const char*>(text); }
                __except (EXCEPTION_EXECUTE_HANDLER) { first = 0; }
                if (first >= 33 && first <= 126) {
                    s_mapSeen = true;
                    return true;
                }
            }

            return !s_mapSeen;
        }

        static bool PreparePath(const char* path) {
            if (!g_initPathBuffer || !g_resourceLoad || !g_resourceSystem || !path) return false;

            PathBuffer buffer{};
            buffer.unknown2 = 0xc00000c8;
            g_initPathBuffer(&buffer, path);
            buffer.unknown4 = 'fcpv';
            g_resourceLoad(g_resourceSystem, &buffer, "");
            return true;
        }

        constexpr int kMaxCachedPaths = 8;
        static char g_cachedPaths[kMaxCachedPaths][96] = {};
        static int  g_cachedPathCount = 0;

        static int FindCachedPath(const char* path) {
            for (int i = 0; i < g_cachedPathCount; ++i) {
                if (strcmp(g_cachedPaths[i], path) == 0) return i;
            }
            return -1;
        }

        static void CachePath(const char* path) {
            if (g_cachedPathCount >= kMaxCachedPaths) return;
            if (FindCachedPath(path) >= 0) return;
            strncpy_s(g_cachedPaths[g_cachedPathCount], path, sizeof(g_cachedPaths[0]) - 1);
            g_cachedPathCount++;
        }

        static bool EnsurePath(const char* path) {
            if (FindCachedPath(path) >= 0) return true;
            if (!PreparePath(path)) return false;
            CachePath(path);
            return true;
        }
    }

    bool Initialize() {
        ParticleResources::Initialize();

        const uintptr_t managerInstr = Memory::FindPattern("client.dll",
            "48 8B 35 ? ? ? ? 44 89 6C 24 ?");
        if (managerInstr) {
            g_managerAddr = Memory::ResolveRelativeAddress(managerInstr, 3, 7);
        }

        g_initPathBuffer = (InitPathBufferFn)Memory::FindPattern("client.dll",
            "48 89 5C 24 ? 57 48 83 EC ? 8B 41 ? 48 8D 79");
        g_createEffect = (CreateEffectFn)Memory::FindPattern("client.dll",
            "4C 8B DC 53 48 81 EC 90 00 00 00 F2 0F 10 05");
        g_setControlPoint = (SetControlPointFn)Memory::FindPattern("client.dll",
            "48 83 EC 58 F3 41 0F 10 51 04 F3 41 0F 10 09 F3 41 0F 10 59 08");
        g_setEntityBinding = (SetEntityBindingFn)Memory::FindPattern("client.dll",
            "41 54 41 55 41 57 48 81 EC 90 00 00 00 4D 8B F9");
        g_destroyEffect = (DestroyEffectFn)Memory::FindPattern("client.dll",
            "83 FA FF 0F 84 ? ? ? ? 41 54");
        g_resourceLoad = (ResourceLoadFn)Memory::FindPattern("resourcesystem.dll",
            "48 89 5C 24 ? 48 89 6C 24 ? 48 89 74 24 ? 57 48 83 EC ? 48 8B 01");
        g_resourceSystem = (uintptr_t)InterfaceManager::Get<void>("resourcesystem.dll", "ResourceSystem013");

        Log("[Lavender] Particles: manager %s, create %s, control %s, binding %s, destroy %s, resource %s, embedded %s\n",
            g_managerAddr ? "ok" : "FAILED",
            g_createEffect ? "ok" : "FAILED",
            g_setControlPoint ? "ok" : "FAILED",
            g_setEntityBinding ? "ok" : "FAILED",
            g_destroyEffect ? "ok" : "FAILED",
            g_resourceSystem ? "ok" : "FAILED",
            ParticleResources::IsInstalled() ? "ok" : "FAILED");

        return g_managerAddr && g_createEffect && g_setControlPoint && g_resourceSystem;
    }

    void Shutdown() {
        ParticleResources::Shutdown();

        ResetCache();
        g_managerAddr = 0;
        g_resourceSystem = 0;
        g_initPathBuffer = nullptr;
        g_resourceLoad = nullptr;
        g_createEffect = nullptr;
        g_setControlPoint = nullptr;
        g_setEntityBinding = nullptr;
        g_destroyEffect = nullptr;
    }

    bool IsReady() {
        return g_managerAddr && g_createEffect && g_setControlPoint && g_resourceSystem;
    }

    uintptr_t Manager() {
        return ReadPtr(g_managerAddr);
    }

    bool Precache(const char* path) {
        if (!IsReady() || !path) return false;
        return EnsurePath(path);
    }

    int Create(const char* path) {
        if (!IsReady() || !path) return -1;
        if (!LevelPresent()) return -1;

        const uintptr_t manager = Manager();
        if (!ValidPtr(manager)) return -1;

        if (!EnsurePath(path)) return -1;

        int effectIndex = -1;
        g_createEffect(manager, &effectIndex, path, 8, 0, 0, 0, 0);
        if (effectIndex < 0) return -1;

        return effectIndex;
    }

    void ResetCache() {
        for (int i = 0; i < g_cachedPathCount; ++i) g_cachedPaths[i][0] = '\0';
        g_cachedPathCount = 0;
    }

    bool Exists(int effect) {
        if (!g_setControlPoint || effect < 0) return false;
        if (!LevelPresent()) return false;

        const uintptr_t manager = Manager();
        if (!ValidPtr(manager)) return false;

        float probe[3] = { 0.0f, 0.0f, 0.0f };
        return g_setControlPoint(manager, effect, 0, probe, 0);
    }

    bool SetControlPoint(int effect, int controlPoint, const float value[3]) {
        if (!g_setControlPoint || effect < 0 || !value) return false;
        if (!LevelPresent()) return false;

        const uintptr_t manager = Manager();
        if (!ValidPtr(manager)) return false;
        return g_setControlPoint(manager, effect, controlPoint, value, 0);
    }

    bool SetEntityBinding(int effect, int controlPoint, uintptr_t entity) {
        if (!g_setEntityBinding || effect < 0 || !ValidPtr(entity)) return false;
        if (!LevelPresent()) return false;

        const uintptr_t manager = Manager();
        if (!ValidPtr(manager)) return false;

        struct DefaultPos {
            intptr_t xy;
            int z;
        } defaultPos;
        defaultPos.xy = static_cast<intptr_t>(0x7f7fffff7f7fffffLL);
        defaultPos.z = 0x7f7fffff;

        return g_setEntityBinding(manager, effect, controlPoint, entity, 1, nullptr, &defaultPos, 1, 0);
    }

    void Destroy(int effect) {
        if (!g_destroyEffect || effect < 0) return;
        if (!LevelPresent()) return;

        const uintptr_t manager = Manager();
        if (!ValidPtr(manager)) return;
        g_destroyEffect(manager, effect, true, true);
    }
}
