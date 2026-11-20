#include "pch.h"
#include "ModelResources.h"
#include "core/diagnostics/Log.h"
#include "core/interfaces/InterfaceManager.h"
#include "core/memory/PatternScan.h"
#include <Windows.h>
#include <cstring>
#include <mutex>
#include <string>
#include <unordered_map>

namespace ModelResources {

    namespace {

        struct BufferString {
            std::uint32_t unk1;
            std::uint32_t unk2;
            union {
                std::uintptr_t str_ptr;
                std::uint8_t   data[0xc8];
            };
            std::uintptr_t unk3;
            std::uintptr_t unk4;
        };

        std::mutex      g_mutex;
        std::uintptr_t  g_resourceSystem = 0;
        std::uintptr_t  g_initPathBuffer = 0;
        std::uintptr_t  g_precacheResource = 0;
        bool            g_logged = false;

        struct CacheEntry {
            unsigned long long binding;
            unsigned long long tick;
        };

        std::unordered_map<std::string, CacheEntry> g_cache;

        bool Resolve() {
            if (g_resourceSystem) return true;

            g_resourceSystem = (std::uintptr_t)InterfaceManager::Get<void>(
                "resourcesystem.dll", "ResourceSystem013");
            g_initPathBuffer = Memory::FindPattern("client.dll",
                "48 89 5C 24 ?? 57 48 83 EC ?? 8B 41 ?? 48 8D 79");
            g_precacheResource = Memory::FindPattern("resourcesystem.dll",
                "40 53 55 57 48 81 EC 80 00 00 00");

            if (!g_logged) {
                g_logged = true;
                Log("[models] resource loader: system=0x%llX init=0x%llX precache=0x%llX\n",
                    (unsigned long long)g_resourceSystem,
                    (unsigned long long)g_initPathBuffer,
                    (unsigned long long)g_precacheResource);
            }

            return g_resourceSystem && g_initPathBuffer && g_precacheResource;
        }

        std::uintptr_t CallGetOrLoad(std::uintptr_t resourceSystem, void* buffer) {
            __try {
                const std::uintptr_t vtable = *(std::uintptr_t*)resourceSystem;
                auto getOrLoad = (std::uintptr_t(*)(std::uintptr_t, void*, std::uint64_t))(
                    *(std::uintptr_t*)(vtable + 79 * 8));
                return getOrLoad(resourceSystem, buffer, 0);
            }
            __except (EXCEPTION_EXECUTE_HANDLER) {
                return 0;
            }
        }
    }

    bool Initialize() {
        return Resolve();
    }

    bool Load(const char* vmdlPath, unsigned long long* outBinding) {
        if (outBinding) *outBinding = 0;
        if (!vmdlPath || !vmdlPath[0]) return false;

        std::lock_guard<std::mutex> lock(g_mutex);
        if (!Resolve()) return false;

        const unsigned long long now = GetTickCount64();
        auto cached = g_cache.find(vmdlPath);
        if (cached != g_cache.end()) {
            if (cached->second.binding != 0) {
                if (outBinding) *outBinding = cached->second.binding;
                return true;
            }
            if (now - cached->second.tick < 3000) return false;
        }

        BufferString buffer{};
        buffer.unk2 = 0xc00000c8;

        Memory::Call<void>(g_initPathBuffer, &buffer, vmdlPath);
        buffer.unk4 = 'ldmv';

        Memory::Call<void>(g_precacheResource, g_resourceSystem, &buffer, "");

        Memory::Call<void>(g_initPathBuffer, &buffer, vmdlPath);
        buffer.unk4 = 'ldmv';

        std::uintptr_t binding = CallGetOrLoad(g_resourceSystem, &buffer);

        g_cache[vmdlPath] = CacheEntry{ (unsigned long long)binding, now };
        if (outBinding) *outBinding = (unsigned long long)binding;
        return binding != 0;
    }
}