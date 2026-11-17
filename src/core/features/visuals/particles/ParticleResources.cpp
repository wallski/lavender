#include "pch.h"
#include "ParticleResources.h"
#include "EmbeddedParticles.h"
#include "../../../diagnostics/Log.h"
#include "../../../memory/PatternScan.h"
#include <cstring>

namespace ParticleResources {

    namespace {

        using ReadFn = uintptr_t(__fastcall*)(uintptr_t request);
        using CompleteFn = void(__fastcall*)(uintptr_t request, int status);
        using AllocFn = uintptr_t(__fastcall*)(uintptr_t asyncFs, uintptr_t size, const char* name);

        ReadFn     g_originalRead = nullptr;
        CompleteFn g_complete = nullptr;
        void**     g_vtable = nullptr;
        bool       g_installed = false;

        volatile LONG g_serveLog = 0;
        volatile LONG g_failLog = 0;

        bool ValidPtr(uintptr_t p) {
            return p >= 0x10000 && p < 0x00007FFFFFFFFFFFULL;
        }

        EmbeddedParticles::Blob FindBlob(const char* name) {
            struct Entry {
                const char* tag;
                const unsigned char* data;
                size_t size;
            };

            static const Entry entries[] = {
                { "snow",   EmbeddedParticles::kSnow,     sizeof(EmbeddedParticles::kSnow) },
                { "rain",   EmbeddedParticles::kRain,     sizeof(EmbeddedParticles::kRain) },
                { "kill",   EmbeddedParticles::kKillStars, sizeof(EmbeddedParticles::kKillStars) },
                { "stars",  EmbeddedParticles::kStars,    sizeof(EmbeddedParticles::kStars) },
                { "tracer", EmbeddedParticles::kTracer,   sizeof(EmbeddedParticles::kTracer) },
                { "sparks", EmbeddedParticles::kSparks,   sizeof(EmbeddedParticles::kSparks) },
                { "fade",   EmbeddedParticles::kFade,     sizeof(EmbeddedParticles::kFade) },
                { "halo",   EmbeddedParticles::kHalo,     sizeof(EmbeddedParticles::kHalo) },
            };

            for (const Entry& entry : entries) {
                if (strstr(name, entry.tag)) {
                    return EmbeddedParticles::Blob{ entry.data, entry.size };
                }
            }

            return EmbeddedParticles::Blob{ nullptr, 0 };
        }

        uintptr_t __fastcall ReadDetour(uintptr_t request) {
            __try {
                if (ValidPtr(request)) {
                    const uint32_t flags = *reinterpret_cast<const uint32_t*>(request - 0xD4);
                    const uint32_t length = flags & 0x3FFFFFFF;

                    if (length > 0 && length < 512) {
                        char path[512] = {};
                        if (flags & 0x40000000) {
                            memcpy(path, reinterpret_cast<const void*>(request - 0xD0), length);
                        }
                        else {
                            const uintptr_t string = *reinterpret_cast<const uintptr_t*>(request - 0xD0);
                            if (ValidPtr(string)) {
                                memcpy(path, reinterpret_cast<const void*>(string), length);
                            }
                        }

                        if (strstr(path, "particles/embedded/")) {
                            const EmbeddedParticles::Blob blob = FindBlob(path);
                            const uintptr_t asyncFs = *reinterpret_cast<const uintptr_t*>(request + 0x18);

                            if (blob.data && blob.size && ValidPtr(asyncFs)) {
                                void** asyncVtable = *reinterpret_cast<void***>(asyncFs);
                                AllocFn alloc = ValidPtr(reinterpret_cast<uintptr_t>(asyncVtable))
                                    ? reinterpret_cast<AllocFn>(asyncVtable[0xB0 / sizeof(void*)])
                                    : nullptr;

                                if (alloc) {
                                    const uintptr_t buffer = alloc(asyncFs, blob.size, path);
                                    if (ValidPtr(buffer)) {
                                        memcpy(reinterpret_cast<void*>(buffer), blob.data, blob.size);
                                        *reinterpret_cast<uintptr_t*>(request + 0x38) = buffer;
                                        *reinterpret_cast<uintptr_t*>(request + 0x40) = blob.size;
                                        *reinterpret_cast<uintptr_t*>(request + 0x48) = blob.size;

                                        if (g_complete) {
                                            g_complete(request - 0xE0, 0);
                                        }

                                        if (InterlockedExchange(&g_serveLog, 1) == 0) {
                                            Log("[Lavender] Particles: served embedded resource %s (%u bytes)\n",
                                                path, static_cast<unsigned>(blob.size));
                                        }
                                        return 0;
                                    }
                                }
                            }

                            if (InterlockedExchange(&g_failLog, 1) == 0) {
                                Log("[Lavender] Particles: embedded resource serve FAILED\n");
                            }
                        }
                    }
                }
            }
            __except (EXCEPTION_EXECUTE_HANDLER) {
            }

            return g_originalRead ? g_originalRead(request) : 0;
        }

        uintptr_t FindCompletionRoutine(uintptr_t readFn) {
            const uint8_t* bytes = reinterpret_cast<const uint8_t*>(readFn);
            for (int i = 0; i < 0x600; i++) {
                const uint8_t* p = bytes + i;
                if (p[0] == 0x48 && p[1] == 0x8D && p[2] == 0x8F && p[3] == 0x20 &&
                    p[4] == 0xFF && p[5] == 0xFF && p[6] == 0xFF && p[7] == 0x8B &&
                    p[8] == 0xD5 && p[9] == 0xE8) {
                    return Memory::ResolveRelativeAddress(reinterpret_cast<uintptr_t>(p + 9), 1, 5);
                }
            }
            return 0;
        }
    }

    bool Initialize() {
        if (g_installed) return true;

        const uintptr_t module = reinterpret_cast<uintptr_t>(GetModuleHandleA("filesystem_stdio.dll"));
        if (!module) {
            Log("[Lavender] Particles: filesystem_stdio.dll not found\n");
            return false;
        }

        const uintptr_t constructor = Memory::FindPattern("filesystem_stdio.dll",
            "00 48 89 07 48 8D 05 ? ? ? ? 48 89 87 E0 00 00 00");
        if (!constructor) {
            Log("[Lavender] Particles: async filesystem pattern NOT FOUND\n");
            return false;
        }

        const uintptr_t vtable = Memory::ResolveRelativeAddress(constructor + 4, 3, 7);
        if (!ValidPtr(vtable)) {
            Log("[Lavender] Particles: async filesystem vtable unresolved\n");
            return false;
        }

        void** entries = reinterpret_cast<void**>(vtable);
        const uintptr_t readFn = reinterpret_cast<uintptr_t>(entries[0]);
        if (!ValidPtr(readFn)) {
            Log("[Lavender] Particles: async filesystem read unresolved\n");
            return false;
        }

        g_complete = reinterpret_cast<CompleteFn>(FindCompletionRoutine(readFn));
        if (!g_complete) {
            Log("[Lavender] Particles: read completion routine NOT FOUND\n");
            return false;
        }

        DWORD oldProtect = 0;
        if (!VirtualProtect(entries, sizeof(void*), PAGE_EXECUTE_READWRITE, &oldProtect)) {
            Log("[Lavender] Particles: vtable protect FAILED\n");
            return false;
        }

        g_originalRead = reinterpret_cast<ReadFn>(entries[0]);
        entries[0] = reinterpret_cast<void*>(&ReadDetour);
        g_vtable = entries;

        VirtualProtect(entries, sizeof(void*), oldProtect, &oldProtect);
        g_installed = true;

        Log("[Lavender] Particles: embedded resource hook installed (vtable %p, read %p, complete %p)\n",
            reinterpret_cast<void*>(vtable), reinterpret_cast<void*>(readFn),
            reinterpret_cast<void*>(g_complete));
        return true;
    }

    void Shutdown() {
        if (g_vtable && g_originalRead) {
            DWORD oldProtect = 0;
            if (VirtualProtect(g_vtable, sizeof(void*), PAGE_EXECUTE_READWRITE, &oldProtect)) {
                g_vtable[0] = reinterpret_cast<void*>(g_originalRead);
                VirtualProtect(g_vtable, sizeof(void*), oldProtect, &oldProtect);
            }
        }

        g_vtable = nullptr;
        g_originalRead = nullptr;
        g_complete = nullptr;
        g_installed = false;
    }

    bool IsInstalled() {
        return g_installed;
    }
}
