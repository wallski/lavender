#include "pch.h"
#include "World.h"
#include "../../../memory/PatternScan.h"
#include "../../../interfaces/InterfaceManager.h"
#include "../../combat/CombatShared.h"
#include "../../../diagnostics/Log.h"
#include "../../../diagnostics/Perf.h"
#include "../skybox/Skybox.h"
#include "../../../../config/OffsetConfig.h"
#include <intrin.h>
#include <cmath>

namespace World {

    static volatile LONG g_fogEnabled = 0;
    static float g_fogDensity = 0.5f;
    static float g_fogAnisotropy = 0.5f;
    static float g_fogDrawDistance = 8000.0f;
    static float g_fogColor[4] = { 0.627f, 0.686f, 0.824f, 1.0f };

    static volatile LONG g_bloomEnabled = 0;
    static float g_bloomValue = 2.0f;

    static volatile LONG g_gammaEnabled = 0;
    static float g_gammaValue = 2.2f;

    static volatile LONG g_dofEnabled = 0;
    static float g_dofNearBlurry = 0.0f;
    static float g_dofNearCrisp = 5.0f;
    static float g_dofFarCrisp = 600.0f;
    static float g_dofFarBlurry = 1400.0f;

    static volatile LONG g_wetnessEnabled = 0;
    static float g_wetnessDensity = 1.8f;
    static float g_wetnessSpeed = 0.8f;

    static volatile LONG g_windEnabled = 0;
    static float g_windStrength = 3.0f;
    static float g_windDirection = 0.0f;
    static float g_windTurbulence = 1.0f;

    static constexpr uint32_t kEnableGradientFog = 0x6E0FAD7E;

    static constexpr uint32_t kDofRanges = 0x2ACAB07C;
    static constexpr uint32_t kBloomScale = 0x565EAF76;
    static constexpr uint32_t kBloomThreshold = 0xBA98A9B0;
    static constexpr uint32_t kBloomWidth = 0x2AE72B37;
    static constexpr uint32_t kBloomStrength = 0xB692902E;
    static constexpr uint32_t kBloomSkybox = 0x1313A424;
    static constexpr uint32_t kGamma = 0x24470A87;
    static constexpr uint32_t kRainExposureToSky = 0x374C1B3C;
    static constexpr uint32_t kRainWetness = 0x0F592812;
    static constexpr uint32_t kRainTimer = 0x2DBEE393;
    static constexpr uint32_t kWindDirection = 0x2A416C12;
    static constexpr uint32_t kWindStrengthFrequency = 0xEB0D997E;

    static volatile LONG g_weatherEnabled = 0;
    static volatile LONG g_weatherType = 0;
    static float g_weatherColor[4] = { 0.459f, 0.471f, 0.557f, 0.565f };

    static uintptr_t g_particleManagerAddr = 0;
    static uintptr_t g_resourceSystem = 0;

    static uintptr_t g_initPathBufferFn = 0;
    static uintptr_t g_resourceLoadFn = 0;
    static uintptr_t g_createEffectFn = 0;
    static uintptr_t g_setControlPointFn = 0;
    static uintptr_t g_setTransformFn = 0;
    static uintptr_t g_destroyEffectFn = 0;

    static int g_effectIndex = -1;
    static int g_lastParticleType = -1;
    static float g_lastRoundStartTime = 0.0f;

    static uintptr_t g_gradientFogGlobal = 0;
    static uintptr_t g_fogInterfaceGlobal = 0;
    static uint64_t g_fogEngineTexture = 0;
    static uint64_t g_fogCurveTexture = 0;
    static uintptr_t g_createFogCurveFn = 0;
    static uintptr_t g_applyFogFn = 0;

    static constexpr uintptr_t kFogTexture = 0x600;
    static constexpr uintptr_t kFogEnabled = 0x639;
    static constexpr uintptr_t kFogNeedsTextures = 0x63A;
    static constexpr uintptr_t kFogDrawDistance = 0x670;
    static constexpr uintptr_t kFogDensity = 0x67C;
    static constexpr uintptr_t kFogFalloff = 0x680;
    static constexpr uintptr_t kFogColor = 0x688;

    struct FogCurvePoint {
        float x;
        float y;
    };

    struct FogCurve {
        int32_t count;
        int32_t padding;
        const FogCurvePoint* points;
    };

    using CreateFogCurveFn = uintptr_t(__fastcall*)(uint64_t* out, const char* name,
        const FogCurve* curve);

    struct ParticleTransform {
        float px, py, pz, pw;
        float qx, qy, qz, qw;
    };

    struct ParticlePathBuffer {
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
    using SetTransformFn = bool(__fastcall*)(uintptr_t manager, int effectIndex, int a3,
        const void* transform, int a5);
    using DestroyEffectFn = void(__fastcall*)(uintptr_t manager, int effectIndex, bool a3, bool a4);

    template <typename T>
    static T SafeRead(uintptr_t address, T fallback = T{}) {
        __try {
            return *reinterpret_cast<T*>(address);
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
            return fallback;
        }
    }

    static bool ValidPtr(uintptr_t p) {
        return p >= 0x10000 && p < 0x00007FFFFFFFFFFFULL;
    }

    static uintptr_t ReadPtr(uintptr_t address) {
        return SafeRead<uintptr_t>(address);
    }

    using SetParamFloatFn = uintptr_t(__fastcall*)(uintptr_t map, uint32_t hash, const void* value);
    using SetParamIntFn = uintptr_t(__fastcall*)(uintptr_t map, uint32_t hash, int value);
    using SetupFogFn = uintptr_t(__fastcall*)(uintptr_t output, int* mode);
    using ApplyFogFn = uintptr_t(__fastcall*)(void* entity, uintptr_t output);

    struct Hook {
        uintptr_t target = 0;
        uint8_t* stub = nullptr;
        uint8_t* tramp = nullptr;
        uint8_t original[5] = { 0 };
        uintptr_t trampFn = 0;
        bool installed = false;
    };

    static Hook g_fogHook;
    static Hook g_intHook;
    static Hook g_floatHook;
    static Hook g_ppHook;

    static SetParamFloatFn g_floatOriginal = nullptr;
    static SetParamIntFn   g_intOriginal = nullptr;
    static SetupFogFn      g_fogOriginal = nullptr;
    static SetParamFloatFn g_ppOriginal = nullptr;

    static volatile LONG g_weatherLog[3] = { 0, 0, 0 };
    static volatile LONG g_weatherUnavailableLog = 0;
    static volatile LONG g_frameStageActive = 1;

    static void* AllocNear(void* hint, size_t size) {
        SYSTEM_INFO si;
        GetSystemInfo(&si);
        uintptr_t gran = si.dwAllocationGranularity;
        uintptr_t base = (uintptr_t)hint & ~(gran - 1);
        for (int i = 1; i < 0x1000; i++) {
            void* mem = VirtualAlloc((void*)(base - (uintptr_t)i * gran), size,
                MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
            if (mem) return mem;
        }
        for (int i = 1; i < 0x1000; i++) {
            void* mem = VirtualAlloc((void*)(base + (uintptr_t)i * gran), size,
                MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
            if (mem) return mem;
        }
        return VirtualAlloc(nullptr, size, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
    }

    static bool IsCopyablePrologue(const uint8_t* b) {
        if (b[0] != 0x48 || b[1] != 0x89) return false;
        if (b[2] != 0x5C && b[2] != 0x6C && b[2] != 0x74) return false;
        if (b[3] != 0x24) return false;
        return true;
    }

    static bool BuildHook(uintptr_t target, void* detour, Hook& hook) {
        if (!target || !detour) return false;

        const uint8_t* bytes = reinterpret_cast<const uint8_t*>(target);
        if (!IsCopyablePrologue(bytes)) return false;

        uint8_t code[5];
        memcpy(code, bytes, sizeof(code));

        uint8_t* stub = (uint8_t*)AllocNear((void*)target, 64);
        uint8_t* tramp = (uint8_t*)AllocNear((void*)target, 64);
        if (!stub || !tramp) {
            if (stub) VirtualFree(stub, 0, MEM_RELEASE);
            if (tramp) VirtualFree(tramp, 0, MEM_RELEASE);
            return false;
        }

        uint8_t* p = stub;
        *p++ = 0x51;
        *p++ = 0x52;
        *p++ = 0x41; *p++ = 0x50;
        *p++ = 0x41; *p++ = 0x51;
        *p++ = 0x48; *p++ = 0x83; *p++ = 0xEC; *p++ = 0x28;
        *p++ = 0x48; *p++ = 0xB8;
        *(uint64_t*)p = (uint64_t)detour; p += 8;
        *p++ = 0xFF; *p++ = 0xD0;
        *p++ = 0x48; *p++ = 0x83; *p++ = 0xC4; *p++ = 0x28;
        *p++ = 0x41; *p++ = 0x59;
        *p++ = 0x41; *p++ = 0x58;
        *p++ = 0x5A;
        *p++ = 0x59;
        *p++ = 0xC3;

        p = tramp;
        memcpy(p, code, 5); p += 5;
        *p++ = 0x48; *p++ = 0xB8;
        *(uint64_t*)p = (uint64_t)(target + 5); p += 8;
        *p++ = 0xFF; *p++ = 0xE0;

        intptr_t rel = (intptr_t)stub - (intptr_t)(target + 5);
        if (rel < INT32_MIN || rel > INT32_MAX) {
            VirtualFree(stub, 0, MEM_RELEASE);
            VirtualFree(tramp, 0, MEM_RELEASE);
            return false;
        }

        DWORD old = 0;
        if (!VirtualProtect((void*)target, 5, PAGE_EXECUTE_READWRITE, &old)) {
            VirtualFree(stub, 0, MEM_RELEASE);
            VirtualFree(tramp, 0, MEM_RELEASE);
            return false;
        }

        uint8_t* patch = (uint8_t*)target;
        patch[0] = 0xE9;
        *(int32_t*)(patch + 1) = (int32_t)rel;

        VirtualProtect((void*)target, 5, old, &old);
        FlushInstructionCache(GetCurrentProcess(), (void*)target, 5);

        hook.target = target;
        hook.stub = stub;
        hook.tramp = tramp;
        hook.trampFn = (uintptr_t)tramp;
        memcpy(hook.original, code, 5);
        hook.installed = true;
        return true;
    }

    static void RemoveHook(Hook& hook) {
        if (hook.installed && hook.target) {
            DWORD old = 0;
            if (VirtualProtect((void*)hook.target, 5, PAGE_EXECUTE_READWRITE, &old)) {
                memcpy((void*)hook.target, hook.original, 5);
                VirtualProtect((void*)hook.target, 5, old, &old);
                FlushInstructionCache(GetCurrentProcess(), (void*)hook.target, 5);
            }
        }
        if (hook.stub) { VirtualFree(hook.stub, 0, MEM_RELEASE); hook.stub = nullptr; }
        if (hook.tramp) { VirtualFree(hook.tramp, 0, MEM_RELEASE); hook.tramp = nullptr; }
        hook.installed = false;
    }

    static uintptr_t __fastcall FloatDetour(uintptr_t map, uint32_t hash, const void* value) {
        const void* use = value;
        __m128 override;
        bool have = false;

        __try {
            if (g_bloomEnabled != 0) {
                const float t = g_bloomValue;
                switch (hash) {
                case kBloomScale:
                    override = _mm_set1_ps(0.3f + t * 1.2f); have = true; break;
                case kBloomThreshold:
                    override = _mm_set1_ps(1.5f - t * 1.2f); have = true; break;
                case kBloomWidth:
                    override = _mm_set1_ps(0.5f + t * 1.5f); have = true; break;
                case kBloomStrength:
                    override = _mm_set1_ps(0.2f + t * 0.6f); have = true; break;
                case kBloomSkybox:
                    override = _mm_set1_ps(0.1f + t * 0.4f); have = true; break;
                default: break;
                }
            }

            if (!have && g_dofEnabled != 0 && hash == kDofRanges) {
                override = _mm_set_ps(g_dofFarBlurry, g_dofFarCrisp,
                    g_dofNearCrisp, g_dofNearBlurry);
                have = true;
            }

            if (!have && g_gammaEnabled != 0 && hash == kGamma) {
                override = _mm_set1_ps(g_gammaValue);
                have = true;
            }

            if (!have && g_wetnessEnabled != 0) {
                if (hash == kRainExposureToSky) {
                    override = _mm_set1_ps(1.0f); have = true;
                }
                else if (hash == kRainWetness) {
                    override = _mm_set1_ps(g_wetnessDensity); have = true;
                }
                else if (hash == kRainTimer) {
                    const float seconds = (float)GetTickCount64() * 0.001f;
                    override = _mm_set1_ps(seconds * g_wetnessSpeed); have = true;
                }
            }

            if (!have && g_windEnabled != 0) {
                if (hash == kWindDirection) {
                    const float radians = g_windDirection * 3.14159265f / 180.0f;
                    override = _mm_set_ps(0.0f, 0.0f, sinf(radians), cosf(radians));
                    have = true;
                }
                else if (hash == kWindStrengthFrequency) {
                    override = _mm_set_ps(g_windTurbulence, g_windStrength,
                        g_windTurbulence, g_windStrength);
                    have = true;
                }
            }
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
            have = false;
        }

        if (have) use = &override;
        return g_floatOriginal ? g_floatOriginal(map, hash, use) : 0;
    }

    static uintptr_t __fastcall IntDetour(uintptr_t map, uint32_t hash, int value) {
        if (g_fogEnabled != 0 && hash == kEnableGradientFog) {
            value = 1;
        }
        return g_intOriginal ? g_intOriginal(map, hash, value) : 0;
    }

    static uint64_t QueryEngineFogTexture() {
        if (g_fogEngineTexture) return g_fogEngineTexture;
        if (!g_fogInterfaceGlobal) return 0;

        __try {
            const uintptr_t iface = SafeRead<uintptr_t>(g_fogInterfaceGlobal);
            if (!ValidPtr(iface)) return 0;

            const uintptr_t vtable = SafeRead<uintptr_t>(iface);
            if (!ValidPtr(vtable)) return 0;

            const uintptr_t readyFn = SafeRead<uintptr_t>(vtable + 0x4a8);
            if (!ValidPtr(readyFn)) return 0;

            if (!reinterpret_cast<bool(__fastcall*)(uintptr_t)>(readyFn)(iface)) return 0;

            const uintptr_t fetchFn = SafeRead<uintptr_t>(vtable + 0x198);
            if (!ValidPtr(fetchFn)) return 0;

            uint64_t buffer[2] = { 0, 0 };
            void* result = reinterpret_cast<void* (__fastcall*)(uintptr_t, void*, int)>(fetchFn)(
                iface, buffer, 7);

            const uint64_t handle = result ? SafeRead<uint64_t>((uintptr_t)result) : buffer[0];
            if (handle) g_fogEngineTexture = handle;
            return handle;
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
            return 0;
        }
    }

    static uint64_t CreateFogCurveTexture() {
        if (g_fogCurveTexture) return g_fogCurveTexture;
        if (!g_createFogCurveFn) return 0;

        FogCurvePoint points[33];
        for (int i = 0; i < 33; i++) {
            points[i].x = (float)i / 32.0f;
            points[i].y = points[i].x;
        }

        FogCurve curve{ 33, 0, points };

        __try {
            uint64_t handle = 0;
            reinterpret_cast<CreateFogCurveFn>(g_createFogCurveFn)(&handle,
                "lavender_fog_curve.vtex", &curve);
            if (handle) g_fogCurveTexture = handle;
            return handle;
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
            return 0;
        }
    }

    static uintptr_t __fastcall FogDetour(uintptr_t output, int* mode) {
        if (g_fogOriginal) {
            g_fogOriginal(output, mode);
        }

        if (g_fogEnabled == 0 || !output || !g_applyFogFn) {
            return 0;
        }

        __try {
            const uintptr_t fog = g_gradientFogGlobal
                ? SafeRead<uintptr_t>(g_gradientFogGlobal)
                : 0;

            uint64_t texture = fog ? SafeRead<uint64_t>(fog + kFogTexture) : 0;
            const char* source = "map";

            if (!texture) {
                texture = QueryEngineFogTexture();
                source = "engine";
            }

            if (!texture) {
                texture = CreateFogCurveTexture();
                source = "curve";
            }

            static uint8_t entity[0x700];
            memset(entity, 0, sizeof(entity));

            *reinterpret_cast<uint64_t*>(entity + kFogTexture) = texture;
            entity[kFogEnabled] = 1;
            entity[kFogNeedsTextures] = 1;
            *reinterpret_cast<float*>(entity + kFogDrawDistance) = g_fogDrawDistance;
            *reinterpret_cast<float*>(entity + kFogDensity) = g_fogDensity;
            *reinterpret_cast<float*>(entity + kFogFalloff) = 0.5f + g_fogAnisotropy * 8.0f;
            *reinterpret_cast<float*>(entity + kFogColor) = g_fogColor[0];
            *reinterpret_cast<float*>(entity + kFogColor + 4) = g_fogColor[1];
            *reinterpret_cast<float*>(entity + kFogColor + 8) = g_fogColor[2];

            reinterpret_cast<ApplyFogFn>(g_applyFogFn)(entity, output);

            static volatile LONG logged = 0;
            if (InterlockedExchange(&logged, 1) == 0) {
                Log("[Lavender] Fog: applied (%s texture)\n", texture ? source : "no");
            }
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
        }

        return 0;
    }

    static uintptr_t __fastcall PostProcessDetour(uintptr_t map, uint32_t hash, const void* value) {
        if (g_dofEnabled != 0 && hash != kDofRanges && g_ppOriginal) {
            __try {
                const __m128 dof = _mm_set_ps(g_dofFarBlurry, g_dofFarCrisp,
                    g_dofNearCrisp, g_dofNearBlurry);
                g_ppOriginal(map, kDofRanges, &dof);
            }
            __except (EXCEPTION_EXECUTE_HANDLER) {
            }
        }
        return g_ppOriginal ? g_ppOriginal(map, hash, value) : 0;
    }

    static const char* const* WeatherPaths(int type) {
        static const char* const snowPaths[] = {
            "particles/embedded/snow.vpcf",
            nullptr
        };
        static const char* const rainPaths[] = {
            "particles/embedded/rain.vpcf",
            nullptr
        };
        static const char* const starPaths[] = {
            "particles/embedded/stars.vpcf",
            nullptr
        };

        switch (type) {
        case 0: return snowPaths;
        case 1: return rainPaths;
        case 2: return starPaths;
        default: return nullptr;
        }
    }

    static const char* WeatherName(int type) {
        switch (type) {
        case 0: return "snow";
        case 1: return "rain";
        case 2: return "stars";
        default: return "weather";
        }
    }

    static void LogWeatherOnce(int type, int effect, bool exists) {
        if (type < 0 || type > 2) return;
        if (InterlockedExchange(&g_weatherLog[type], 1) != 0) return;
        if (effect >= 0) Log("[Lavender] Weather: %s index=%d exists=%d\n", WeatherName(type), effect, exists ? 1 : 0);
        else             Log("[Lavender] Weather: %s effect create FAILED\n", WeatherName(type));
    }

    static void LogWeatherUnavailable() {
        if (InterlockedExchange(&g_weatherUnavailableLog, 1) == 0) {
            Log("[Lavender] Weather: particle hooks unavailable\n");
        }
    }

    static void ReleaseParticles() {
        if (g_effectIndex == -1) return;

        const uintptr_t manager = ReadPtr(g_particleManagerAddr);
        if (ValidPtr(manager) && g_destroyEffectFn) {
            reinterpret_cast<DestroyEffectFn>(g_destroyEffectFn)(manager, g_effectIndex, true, true);
        }

        g_effectIndex = -1;
        g_lastParticleType = -1;
    }

    static bool EffectExists(uintptr_t manager, int effectIndex) {
        if (!g_setControlPointFn || effectIndex < 0) return false;

        float point[3] = { 0.0f, 0.0f, 0.0f };
        return reinterpret_cast<SetControlPointFn>(g_setControlPointFn)(manager, effectIndex, 0,
            point, 0);
    }

    static void CreateParticle() {
        const uintptr_t manager = ReadPtr(g_particleManagerAddr);
        if (!ValidPtr(manager)) return;

        const char* const* paths = WeatherPaths(g_weatherType);
        if (!paths) return;
        if (!g_initPathBufferFn || !g_resourceLoadFn || !g_createEffectFn || !g_resourceSystem) {
            LogWeatherUnavailable();
            return;
        }

        int created[4] = { -1, -1, -1, -1 };
        int createdCount = 0;
        int chosen = -1;
        bool chosenExists = false;

        for (int i = 0; paths[i] && createdCount < 4; i++) {
            const char* path = paths[i];

            ParticlePathBuffer buffer{};
            buffer.unknown2 = 0xc00000c8;
            reinterpret_cast<InitPathBufferFn>(g_initPathBufferFn)(&buffer, path);
            buffer.unknown4 = 'fcpv';

            reinterpret_cast<ResourceLoadFn>(g_resourceLoadFn)(g_resourceSystem, &buffer, "");

            int effectIndex = -1;
            reinterpret_cast<CreateEffectFn>(g_createEffectFn)(manager, &effectIndex, path,
                8, 0, 0, 0, 0);
            if (effectIndex == -1) continue;

            created[createdCount++] = effectIndex;

            const bool exists = EffectExists(manager, effectIndex);
            if (chosen == -1 && exists) {
                chosen = effectIndex;
                chosenExists = true;
            }
        }

        if (chosen == -1 && createdCount > 0) {
            chosen = created[0];
            chosenExists = EffectExists(manager, chosen);
        }

        if (g_destroyEffectFn) {
            for (int i = 0; i < createdCount; i++) {
                if (created[i] != -1 && created[i] != chosen) {
                    reinterpret_cast<DestroyEffectFn>(g_destroyEffectFn)(manager, created[i],
                        true, true);
                }
            }
        }

        if (chosen != -1) {
            g_effectIndex = chosen;
            g_lastParticleType = g_weatherType;
        }

        LogWeatherOnce(g_weatherType, chosen, chosenExists);
    }

    static void UpdateParticles() {
        if (g_effectIndex != -1 && g_lastParticleType != g_weatherType) {
            ReleaseParticles();
        }

        if (g_effectIndex == -1) {
            CreateParticle();
            if (g_effectIndex == -1) return;
        }

        const uintptr_t manager = ReadPtr(g_particleManagerAddr);
        const uintptr_t viewPawn = CombatShared::GetLocalPawn();
        if (!ValidPtr(manager) || !ValidPtr(viewPawn)) return;

        const uintptr_t node = SafeRead<uintptr_t>(viewPawn + OffsetConfig::fields.m_pGameSceneNode);
        if (!ValidPtr(node)) return;

        const Vec3 origin = SafeRead<Vec3>(node + OffsetConfig::fields.m_vecAbsOrigin);
        if (!g_setControlPointFn) return;

        if (g_weatherType == 1 && g_windEnabled != 0) {
            const float direction = g_windDirection * 3.14159265f / 180.0f;
            const float strength = (g_windStrength / 5.0f < 0.0f) ? 0.0f
                : (g_windStrength / 5.0f > 1.0f ? 1.0f : g_windStrength / 5.0f);
            const float turbulence = (g_windTurbulence / 5.0f < 0.0f) ? 0.0f
                : (g_windTurbulence / 5.0f > 1.0f ? 1.0f : g_windTurbulence / 5.0f);

            float vx = strength * cosf(direction);
            float vy = strength * sinf(direction);

            if (turbulence > 0.0f) {
                const double time = (double)GetTickCount64() * 0.0006;
                const float noiseX = (float)(0.60 * sin(time * 0.90 + 0.3)
                    + 0.30 * sin(time * 2.30 + 1.7) + 0.15 * sin(time * 5.10 + 4.2));
                const float noiseY = (float)(0.60 * sin(time * 1.10 + 2.0)
                    + 0.30 * sin(time * 2.70 + 0.5) + 0.15 * sin(time * 4.60 + 3.1));
                vx += turbulence * 0.9f * noiseX;
                vy += turbulence * 0.9f * noiseY;
            }

            const float magnitude = sqrtf(vx * vx + vy * vy) > 1.0f ? 1.0f : sqrtf(vx * vx + vy * vy);
            const float tilt = magnitude * 80.0f * 3.14159265f / 180.0f;
            const float heading = (vx != 0.0f || vy != 0.0f) ? atan2f(vy, vx) : 0.0f;
            const float sine = sinf(tilt * 0.5f);

            ParticleTransform transform{};
            transform.px = origin.x;
            transform.py = origin.y;
            transform.pz = origin.z;
            transform.pw = 0.0f;
            transform.qx = sinf(heading) * sine;
            transform.qy = -cosf(heading) * sine;
            transform.qz = 0.0f;
            transform.qw = cosf(tilt * 0.5f);

            if (g_setTransformFn) {
                reinterpret_cast<SetTransformFn>(g_setTransformFn)(manager, g_effectIndex, 0,
                    &transform, 0);
            }
        }
        else {
            reinterpret_cast<SetControlPointFn>(g_setControlPointFn)(manager, g_effectIndex, 0,
                &origin, 0);
        }

        const Vec3 color{ g_weatherColor[0] * 255.0f, g_weatherColor[1] * 255.0f,
            g_weatherColor[2] * 255.0f };
        reinterpret_cast<SetControlPointFn>(g_setControlPointFn)(manager, g_effectIndex, 1,
            &color, 0);
    }

    void OnTick() {
        __try {
            if (g_weatherEnabled == 0) {
                if (g_effectIndex != -1) ReleaseParticles();
                g_lastParticleType = -1;
                return;
            }

            if (!OffsetConfig::globals.dwGameRules) {
                ReleaseParticles();
                return;
            }

            const uintptr_t gameRules = ReadPtr(OffsetConfig::globals.dwGameRules);
            if (!ValidPtr(gameRules) || !OffsetConfig::fields.m_fRoundStartTime) {
                ReleaseParticles();
                return;
            }

            const float roundStartTime = SafeRead<float>(gameRules + OffsetConfig::fields.m_fRoundStartTime);
            if (roundStartTime != g_lastRoundStartTime) {
                ReleaseParticles();
                g_lastRoundStartTime = roundStartTime;
            }

            UpdateParticles();
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
            g_effectIndex = -1;
            g_lastParticleType = -1;
        }
    }

    static void OnFrameStage(int stage) {
        if (g_frameStageActive == 0 || stage != 7) return;

        const long long start = Perf::Now();

        __try {
            OnTick();
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
        }

        Perf::Add(Perf::Slot::World, Perf::Now() - start);
    }

    static uintptr_t FindGradientFogGlobal(uintptr_t function) {
        if (!function) return 0;

        const uint8_t* bytes = reinterpret_cast<const uint8_t*>(function);
        for (int i = 0; i < 0x400; i++) {
            const uint8_t* p = bytes + i;
            if (p[0] != 0x48 || p[1] != 0x8B || p[2] != 0x0D) continue;
            if (p[7] != 0x48 || p[8] != 0x85 || p[9] != 0xC9) continue;
            if (p[10] != 0x0F || p[11] != 0x85) continue;
            return Memory::ResolveRelativeAddress(function + i, 3, 7);
        }

        return 0;
    }

    bool Initialize() {
        const uintptr_t setupFog = Memory::FindPattern("client.dll",
            "48 89 5C 24 ? 48 89 6C 24 ? 48 89 74 24 ? 48 89 4C 24 ? "
            "57 41 54 41 55 41 56 41 57 48 83 EC 20 48 63 02");

        const uintptr_t intSetter = Memory::FindPattern("client.dll",
            "48 89 6C 24 ? 48 89 74 24 ? 57 48 83 EC 20 66 0F 6E CA 41 8B F0");

        const uintptr_t floatCall = Memory::FindPattern("client.dll",
            "BA 63 FF 01 4B 49 8B CF 0F 10 00 0F 29 44 24 30 E8 ? ? ? ?");
        const uintptr_t floatSetter = floatCall
            ? Memory::ResolveRelativeAddress(floatCall + 16, 1, 5)
            : 0;

        const uintptr_t resourceCall = Memory::FindPattern("client.dll",
            "48 8D 8F 80 01 00 00 BA 16 1B E4 13 E8");

        const uintptr_t postProcessCall = Memory::FindPattern("engine2.dll",
            "E8 ? ? ? ? 44 0F 28 94 24");
        const uintptr_t postProcess = postProcessCall
            ? Memory::ResolveRelativeAddress(postProcessCall, 1, 5)
            : 0;

        bool ok = true;

        g_gradientFogGlobal = FindGradientFogGlobal(setupFog);

        if (resourceCall) {
            const uint8_t* bytes = reinterpret_cast<const uint8_t*>(resourceCall);
            for (int i = 1; i < 0x100; i++) {
                const uint8_t* p = bytes - i;
                if (p[0] == 0x48 && p[1] == 0x8B && p[2] == 0x0D) {
                    g_fogInterfaceGlobal = Memory::ResolveRelativeAddress((uintptr_t)p, 3, 7);
                    break;
                }
            }
        }

        g_createFogCurveFn = Memory::FindPattern("client.dll",
            "48 8B C4 48 89 58 10 55 56 57 41 54 41 55 41 56 41 57 48 8D 68 98 "
            "48 81 EC 30 01 00 00");

        g_applyFogFn = Memory::FindPattern("client.dll",
            "48 89 5C 24 20 56 57 41 57 48 83 EC 60 F3 0F 10 81 78 06 00 00");

        Log("[Lavender] Fog: apply %s, engine texture %s, curve texture %s\n",
            g_applyFogFn ? "ok" : "FAILED",
            g_fogInterfaceGlobal ? "ok" : "FAILED",
            g_createFogCurveFn ? "ok" : "FAILED");

        if (setupFog && BuildHook(setupFog, (void*)&FogDetour, g_fogHook)) {
            g_fogOriginal = (SetupFogFn)g_fogHook.trampFn;
        }
        else {
            ok = false;
        }

        if (intSetter && BuildHook(intSetter, (void*)&IntDetour, g_intHook)) {
            g_intOriginal = (SetParamIntFn)g_intHook.trampFn;
        }
        else {
            ok = false;
        }

        if (floatSetter && BuildHook(floatSetter, (void*)&FloatDetour, g_floatHook)) {
            g_floatOriginal = (SetParamFloatFn)g_floatHook.trampFn;
        }
        else {
            ok = false;
        }

        if (postProcess && BuildHook(postProcess, (void*)&PostProcessDetour, g_ppHook)) {
            g_ppOriginal = (SetParamFloatFn)g_ppHook.trampFn;
        }

        const bool weatherTicking = Skybox::AddFrameStageCallback(&OnFrameStage);

        const uintptr_t particleManagerInstr = Memory::FindPattern("client.dll",
            "48 8B 35 ? ? ? ? 44 89 6C 24 ?");
        if (particleManagerInstr) {
            g_particleManagerAddr = Memory::ResolveRelativeAddress(particleManagerInstr, 3, 7);
        }

        g_initPathBufferFn = Memory::FindPattern("client.dll",
            "48 89 5C 24 ? 57 48 83 EC ? 8B 41 ? 48 8D 79");
        g_createEffectFn = Memory::FindPattern("client.dll",
            "4C 8B DC 53 48 81 EC 90 00 00 00 F2 0F 10 05");
        g_destroyEffectFn = Memory::FindPattern("client.dll",
            "83 FA FF 0F 84 ? ? ? ? 41 54");
        g_setControlPointFn = Memory::FindPattern("client.dll",
            "48 83 EC 58 F3 41 0F 10 51 04 F3 41 0F 10 09 F3 41 0F 10 59 08");
        g_setTransformFn = Memory::FindPattern("client.dll",
            "48 89 5C 24 ? 48 89 6C 24 ? 48 89 74 24 ? 57 48 83 EC 40 48 8B F9 49 8B E9");
        g_resourceLoadFn = Memory::FindPattern("resourcesystem.dll",
            "48 89 5C 24 ? 48 89 6C 24 ? 48 89 74 24 ? 57 48 83 EC ? 48 8B 01");
        g_resourceSystem = (uintptr_t)InterfaceManager::Get<void>("resourcesystem.dll", "ResourceSystem013");

        Log("[Lavender] World hooks: fog %s, int %s, float %s, post %s, frame %s\n",
            g_fogHook.installed ? "ok" : "FAILED",
            g_intHook.installed ? "ok" : "FAILED",
            g_floatHook.installed ? "ok" : "FAILED",
            g_ppHook.installed ? "ok" : "FAILED",
            weatherTicking ? "ok" : "FAILED");

        Log("[Lavender] Weather: manager %s, create %s, control %s, transform %s, destroy %s, resource %s\n",
            g_particleManagerAddr ? "ok" : "FAILED",
            g_createEffectFn ? "ok" : "FAILED",
            g_setControlPointFn ? "ok" : "FAILED",
            g_setTransformFn ? "ok" : "FAILED",
            g_destroyEffectFn ? "ok" : "FAILED",
            g_resourceSystem ? "ok" : "FAILED");

        return ok;
    }

    void OnLevelChange() {
        g_effectIndex = -1;
        g_lastParticleType = -1;
    }

    void Shutdown() {
        InterlockedExchange(&g_frameStageActive, 0);
        ReleaseParticles();

        RemoveHook(g_fogHook);
        RemoveHook(g_intHook);
        RemoveHook(g_floatHook);
        RemoveHook(g_ppHook);

        g_fogOriginal = nullptr;
        g_intOriginal = nullptr;
        g_floatOriginal = nullptr;
        g_ppOriginal = nullptr;

        g_particleManagerAddr = 0;
        g_resourceSystem = 0;
        g_gradientFogGlobal = 0;
        g_fogInterfaceGlobal = 0;
        g_fogEngineTexture = 0;
        g_fogCurveTexture = 0;
        g_createFogCurveFn = 0;
        g_applyFogFn = 0;
        g_initPathBufferFn = 0;
        g_resourceLoadFn = 0;
        g_createEffectFn = 0;
        g_setControlPointFn = 0;
        g_setTransformFn = 0;
        g_destroyEffectFn = 0;
    }

    bool  IsFogEnabled() { return g_fogEnabled != 0; }
    void  SetFogEnabled(bool enabled) { InterlockedExchange(&g_fogEnabled, enabled ? 1 : 0); }

    float GetFogDensity() { return g_fogDensity; }
    void  SetFogDensity(float value) { g_fogDensity = value; }

    float GetFogAnisotropy() { return g_fogAnisotropy; }
    void  SetFogAnisotropy(float value) { g_fogAnisotropy = value; }

    float GetFogDrawDistance() { return g_fogDrawDistance; }
    void  SetFogDrawDistance(float value) { g_fogDrawDistance = value; }

    float* GetFogColor() { return g_fogColor; }
    void   SetFogColor(const float color[4]) {
        g_fogColor[0] = color[0];
        g_fogColor[1] = color[1];
        g_fogColor[2] = color[2];
        g_fogColor[3] = color[3];
    }

    bool  IsBloomEnabled() { return g_bloomEnabled != 0; }
    void  SetBloomEnabled(bool enabled) { InterlockedExchange(&g_bloomEnabled, enabled ? 1 : 0); }

    float GetBloomValue() { return g_bloomValue; }
    void  SetBloomValue(float value) { g_bloomValue = value; }

    bool  IsGammaEnabled() { return g_gammaEnabled != 0; }
    void  SetGammaEnabled(bool enabled) { InterlockedExchange(&g_gammaEnabled, enabled ? 1 : 0); }

    float GetGammaValue() { return g_gammaValue; }
    void  SetGammaValue(float value) { g_gammaValue = value; }

    bool  IsDofEnabled() { return g_dofEnabled != 0; }
    void  SetDofEnabled(bool enabled) { InterlockedExchange(&g_dofEnabled, enabled ? 1 : 0); }

    float GetDofNearBlurry() { return g_dofNearBlurry; }
    void  SetDofNearBlurry(float value) { g_dofNearBlurry = value; }

    float GetDofNearCrisp() { return g_dofNearCrisp; }
    void  SetDofNearCrisp(float value) { g_dofNearCrisp = value; }

    float GetDofFarCrisp() { return g_dofFarCrisp; }
    void  SetDofFarCrisp(float value) { g_dofFarCrisp = value; }

    float GetDofFarBlurry() { return g_dofFarBlurry; }
    void  SetDofFarBlurry(float value) { g_dofFarBlurry = value; }

    bool  IsWetnessEnabled() { return g_wetnessEnabled != 0; }
    void  SetWetnessEnabled(bool enabled) { InterlockedExchange(&g_wetnessEnabled, enabled ? 1 : 0); }

    float GetWetnessDensity() { return g_wetnessDensity; }
    void  SetWetnessDensity(float value) { g_wetnessDensity = value; }

    float GetWetnessSpeed() { return g_wetnessSpeed; }
    void  SetWetnessSpeed(float value) { g_wetnessSpeed = value; }

    bool  IsWindEnabled() { return g_windEnabled != 0; }
    void  SetWindEnabled(bool enabled) { InterlockedExchange(&g_windEnabled, enabled ? 1 : 0); }

    float GetWindStrength() { return g_windStrength; }
    void  SetWindStrength(float value) { g_windStrength = value; }

    float GetWindDirection() { return g_windDirection; }
    void  SetWindDirection(float value) { g_windDirection = value; }

    float GetWindTurbulence() { return g_windTurbulence; }
    void  SetWindTurbulence(float value) { g_windTurbulence = value; }

    bool  IsWeatherEnabled() { return g_weatherEnabled != 0; }
    void  SetWeatherEnabled(bool enabled) { InterlockedExchange(&g_weatherEnabled, enabled ? 1 : 0); }

    int   GetWeatherType() { return g_weatherType; }
    void  SetWeatherType(int type) {
        if (type < 0) type = 0;
        if (type > 2) type = 2;
        InterlockedExchange(&g_weatherType, type);
    }

    float* GetWeatherColor() { return g_weatherColor; }
    void   SetWeatherColor(const float color[4]) {
        g_weatherColor[0] = color[0];
        g_weatherColor[1] = color[1];
        g_weatherColor[2] = color[2];
        g_weatherColor[3] = color[3];
    }
}
