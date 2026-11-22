#include "pch.h"
#include "Accuracy.h"
#include "../../../config/OffsetConfig.h"
#include "../../../core/memory/PatternScan.h"
#include "../../../core/systems/schemas/Schemas.h"
#include "../../../core/diagnostics/Log.h"
#include "../../../core/diagnostics/Crash.h"
#include "../../math/math.hpp"
#include "../../math/hash.hpp"
#include <atomic>
#include <cstring>
#include <cstdint>
#include <cmath>

namespace Accuracy {

    // Patches the game's GetRandomSeed to observe the real shot tick. Off by
    // default: the solver only needs the tick it stamps itself.
    static constexpr bool kSeedObserverEnabled = false;

    static uintptr_t g_getInaccuracy = 0;
    static uintptr_t g_getAimPunch = 0;
    static uintptr_t g_getTickViewAngles = 0;
    static uintptr_t g_calculateSpread = 0;

    // ---------------------------------------------------------------------
    //  Game-side seed call observation
    // ---------------------------------------------------------------------
    // NOTE: deliberately no thread_local here. A manually mapped DLL does not get
    // the CRT's dynamic TLS initialisation in every loader, and a lazily
    // initialised thread_local can spin forever on first use (which looks exactly
    // like the game hanging). The CreateMove path is single-threaded anyway.
    static int t_ownCallDepth = 0;

    static std::atomic<bool> g_seedSampleValid{ false };
    static std::atomic<int> g_seedSampleTick{ 0 };
    static std::atomic<int> g_seedSampleTickBase{ 0 };
    static std::atomic<std::uint32_t> g_seedSampleAngleX{ 0 };
    static std::atomic<std::uint32_t> g_seedSampleAngleY{ 0 };
    static std::atomic<std::uint32_t> g_seedSampleAngleZ{ 0 };
    static std::atomic<int> g_seedBias{ 0 };
    static std::atomic<bool> g_seedBiasValid{ false };

    static uintptr_t g_seedHookFn = 0;
    static std::uint8_t g_seedHookOriginal[5]{};

    static std::uintptr_t AllocNear(std::uintptr_t hint, size_t size) {
        SYSTEM_INFO si{};
        GetSystemInfo(&si);
        const uintptr_t gran = si.dwAllocationGranularity;
        const uintptr_t base = hint & ~(gran - 1);
        for (int i = 1; i < 0x1000; ++i) {
            void* mem = VirtualAlloc((void*)(base - (uintptr_t)i * gran), size,
                MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
            if (mem) return (std::uintptr_t)mem;
        }
        for (int i = 1; i < 0x1000; ++i) {
            void* mem = VirtualAlloc((void*)(base + (uintptr_t)i * gran), size,
                MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
            if (mem) return (std::uintptr_t)mem;
        }
        return (std::uintptr_t)VirtualAlloc(nullptr, size, MEM_RESERVE | MEM_COMMIT,
            PAGE_EXECUTE_READWRITE);
    }

    extern "C" void Accuracy_SeedObserver(const void* anglesPtr, int tick) {
        if (t_ownCallDepth > 0) return;

        __try {
            const auto* ang = reinterpret_cast<const math::vector3*>(anglesPtr);
            std::uint32_t bx = 0, by = 0, bz = 0;
            if (ang) {
                std::memcpy(&bx, &ang->x, 4);
                std::memcpy(&by, &ang->y, 4);
                std::memcpy(&bz, &ang->z, 4);
            }

            int tickBase = 0;
            if (OffsetConfig::globals.dwLocalPlayerController) {
                const auto ctrl = *reinterpret_cast<std::uintptr_t*>(OffsetConfig::globals.dwLocalPlayerController);
                if (ctrl > 0x10000) {
                    static int s_tickBaseOff = -1;
                    if (s_tickBaseOff < 0)
                        s_tickBaseOff = static_cast<int>(SCHEMA("CBasePlayerController", "m_nTickBase"_hash));
                    if (s_tickBaseOff > 0)
                        tickBase = *reinterpret_cast<int*>(ctrl + s_tickBaseOff);
                }
            }

            g_seedSampleAngleX.store(bx, std::memory_order_relaxed);
            g_seedSampleAngleY.store(by, std::memory_order_relaxed);
            g_seedSampleAngleZ.store(bz, std::memory_order_relaxed);
            g_seedSampleTickBase.store(tickBase, std::memory_order_relaxed);
            g_seedSampleTick.store(tick, std::memory_order_relaxed);
            g_seedSampleValid.store(true, std::memory_order_release);

            if (tickBase > 0) {
                const int bias = tick - tickBase;
                if (bias >= -16 && bias <= 8) {
                    g_seedBias.store(bias, std::memory_order_relaxed);
                    g_seedBiasValid.store(true, std::memory_order_relaxed);
                }
            }
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {}
    }

    // Patches the game's GetRandomSeed entry with a jmp to a stub that records the
    // (angles, tick) of every real shot, then executes the displaced instruction and
    // returns to the original code. Our own calls run through it too but are ignored
    // via t_ownCallDepth.
    static bool InstallSeedObserver(std::uintptr_t fn) {
        if (fn < 0x10000) return false;

        const std::uint8_t expected[5] = { 0x48, 0x89, 0x5C, 0x24, 0x08 };
        std::uint8_t current[5]{};
        __try { std::memcpy(current, reinterpret_cast<void*>(fn), 5); }
        __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
        if (std::memcmp(current, expected, sizeof(expected)) != 0) return false;

        auto* stub = reinterpret_cast<std::uint8_t*>(AllocNear(fn, 96));
        if (!stub) return false;

        uint8_t* p = stub;
        // save argument registers
        *p++ = 0x51;                                  // push rcx
        *p++ = 0x52;                                  // push rdx
        *p++ = 0x41; *p++ = 0x50;                     // push r8
        *p++ = 0x41; *p++ = 0x51;                     // push r9
        *p++ = 0x41; *p++ = 0x52;                     // push r10
        *p++ = 0x41; *p++ = 0x53;                     // push r11
        *p++ = 0x48; *p++ = 0x83; *p++ = 0xEC; *p++ = 0x28;   // sub rsp, 0x28
        *p++ = 0x48; *p++ = 0x8B; *p++ = 0xCA;        // mov rcx, rdx (angles)
        *p++ = 0x44; *p++ = 0x89; *p++ = 0xC2;        // mov edx, r8d (tick)
        *p++ = 0x48; *p++ = 0xB8;                     // mov rax, imm64
        *reinterpret_cast<void**>(p) = (void*)&Accuracy_SeedObserver; p += 8;
        *p++ = 0xFF; *p++ = 0xD0;                     // call rax
        *p++ = 0x48; *p++ = 0x83; *p++ = 0xC4; *p++ = 0x28;   // add rsp, 0x28
        *p++ = 0x41; *p++ = 0x5B;                     // pop r11
        *p++ = 0x41; *p++ = 0x5A;                     // pop r10
        *p++ = 0x41; *p++ = 0x59;                     // pop r9
        *p++ = 0x41; *p++ = 0x58;                     // pop r8
        *p++ = 0x5A;                                  // pop rdx
        *p++ = 0x59;                                  // pop rcx
        // displaced instruction: mov [rsp+8], rbx
        *p++ = 0x48; *p++ = 0x89; *p++ = 0x5C; *p++ = 0x24; *p++ = 0x08;
        *p++ = 0x48; *p++ = 0xB8;                     // mov rax, imm64
        *reinterpret_cast<void**>(p) = (void*)(fn + 5); p += 8;
        *p++ = 0xFF; *p++ = 0xE0;                     // jmp rax

        const intptr_t rel = (intptr_t)stub - (intptr_t)(fn + 5);
        if (rel < INT32_MIN || rel > INT32_MAX) return false;

        DWORD old = 0;
        if (!VirtualProtect((void*)fn, 5, PAGE_EXECUTE_READWRITE, &old)) return false;
        g_seedHookFn = fn;
        std::memcpy(g_seedHookOriginal, current, 5);
        auto* patch = reinterpret_cast<std::uint8_t*>(fn);
        patch[0] = 0xE9;
        const int32_t rel32 = static_cast<int32_t>(rel);
        std::memcpy(patch + 1, &rel32, 4);
        VirtualProtect((void*)fn, 5, old, &old);
        FlushInstructionCache(GetCurrentProcess(), (void*)fn, 5);

        Log("[Lavender] Accuracy: seed observer installed (fn=%p stub=%p)\n", (void*)fn, (void*)stub);
        return true;
    }

    SeedCallSample GetLastSeedCall() {
        SeedCallSample s{};
        if (!g_seedSampleValid.load(std::memory_order_acquire)) return s;
        s.tick = g_seedSampleTick.load(std::memory_order_relaxed);
        s.tickBase = g_seedSampleTickBase.load(std::memory_order_relaxed);
        std::uint32_t bx = g_seedSampleAngleX.load(std::memory_order_relaxed);
        std::uint32_t by = g_seedSampleAngleY.load(std::memory_order_relaxed);
        std::uint32_t bz = g_seedSampleAngleZ.load(std::memory_order_relaxed);
        std::memcpy(&s.angles.x, &bx, 4);
        std::memcpy(&s.angles.y, &by, 4);
        std::memcpy(&s.angles.z, &bz, 4);
        s.valid = true;
        return s;
    }

    int GetSeedTickBias() {
        return g_seedBiasValid.load(std::memory_order_relaxed)
            ? g_seedBias.load(std::memory_order_relaxed) : 0;
    }

    static bool MatchesSeedPrologue(uintptr_t address) {
        static const std::uint8_t sig[13] = {
            0x48, 0x89, 0x5C, 0x24, 0x08, 0x57, 0x48, 0x81, 0xEC, 0xF0, 0x00, 0x00, 0x00
        };
        __try {
            return std::memcmp(reinterpret_cast<const void*>(address), sig, sizeof(sig)) == 0;
        }
        __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    }

    // Fallback: find the seed helper through a call site near the spread function.
    static uintptr_t ResolveSeedFromCallers(uintptr_t around, int back, int fwd) {
        if (!around) return 0;
        for (int off = -back; off <= fwd; ++off) {
            const uintptr_t at = around + off;
            std::uint8_t op = 0;
            __try { op = *reinterpret_cast<std::uint8_t*>(at); }
            __except (EXCEPTION_EXECUTE_HANDLER) { continue; }
            if (op != 0xE8) continue;

            std::int32_t rel = 0;
            __try { rel = *reinterpret_cast<std::int32_t*>(at + 1); }
            __except (EXCEPTION_EXECUTE_HANDLER) { continue; }

            const uintptr_t target = at + 5 + rel;
            if (MatchesSeedPrologue(target)) return target;
        }
        return 0;
    }

    bool Initialize() {
        g_getInaccuracy = Memory::FindPattern("client.dll",
            "48 89 5C 24 ? 55 56 57 48 81 EC ? ? ? ? 44 0F 29 84 24");
        g_getAimPunch = Memory::FindPattern("client.dll",
            "48 89 5C 24 08 55 56 57 48 8D 6C 24 B9");

        // The long variant with the inline call was dropped in build 14198; the
        // 13-byte prologue below is still a unique match.
        g_getTickViewAngles = Memory::FindPattern("client.dll",
            "48 89 5C 24 08 57 48 81 EC F0 00 00 00 F3 0F 10 0A");

        const auto spreadCall = Memory::FindPattern("client.dll",
            "28 F3 44 0F 11 44 24 20 E8 ? ? ? ? 48 8D 85 B0 00 00 00");
        if (spreadCall) {
            g_calculateSpread = Memory::ResolveRelativeAddress(spreadCall + 8, 1, 5);
        }

        // Last resort: pull the seed function out of a nearby call site.
        if (!g_getTickViewAngles) {
            g_getTickViewAngles = ResolveSeedFromCallers(spreadCall, 0x400, 0x400);
            if (!g_getTickViewAngles) g_getTickViewAngles = ResolveSeedFromCallers(g_calculateSpread, 0x800, 0x800);
        }

        Log("[Lavender] Accuracy: inacc %p punch %p seed %p spread %p (seedVia=%s)\n",
            (void*)g_getInaccuracy, (void*)g_getAimPunch, (void*)g_getTickViewAngles,
            (void*)g_calculateSpread,
            !g_getTickViewAngles ? "FAIL" : "ok");

        if (g_getTickViewAngles) {
            // Kept behind a build flag: this patches a game function, and it is not
            // needed for the base solve (the shot tick defaults to tickbase). Enable
            // once the seeded path itself is proven, to learn the render-tick offset.
            if (kSeedObserverEnabled) {
                if (!InstallSeedObserver(g_getTickViewAngles))
                    Log("[Lavender] Accuracy: seed observer NOT installed (prologue mismatch)\n");
            }
            else {
                Log("[Lavender] Accuracy: seed observer disabled (flag)\n");
            }
        }

        return g_getInaccuracy && g_getAimPunch && g_getTickViewAngles && g_calculateSpread;
    }

    void Shutdown() {
        // Put the game's GetRandomSeed prologue back before the module can unload,
        // otherwise the patched jmp would land in freed memory.
        if (g_seedHookFn) {
            DWORD old = 0;
            if (VirtualProtect((void*)g_seedHookFn, 5, PAGE_EXECUTE_READWRITE, &old)) {
                std::memcpy((void*)g_seedHookFn, g_seedHookOriginal, 5);
                VirtualProtect((void*)g_seedHookFn, 5, old, &old);
                FlushInstructionCache(GetCurrentProcess(), (void*)g_seedHookFn, 5);
            }
            g_seedHookFn = 0;
        }

        g_getInaccuracy = 0;        g_getAimPunch = 0;
        g_getTickViewAngles = 0;
        g_calculateSpread = 0;
    }

    float GetInaccuracy(uintptr_t weapon) {
        if (!g_getInaccuracy || weapon < 0x10000) return 0.0f;
        using Fn = float(*)(uintptr_t, void*, void*);
        __try { return reinterpret_cast<Fn>(g_getInaccuracy)(weapon, nullptr, nullptr); }
        __except (EXCEPTION_EXECUTE_HANDLER) { return 0.0f; }
    }

    float GetSpread(uintptr_t weaponVData) {
        if (weaponVData < 0x10000) return 0.0f;
        const auto off = SCHEMA("CCSWeaponBaseVData", "m_flSpread"_hash);
        if (!off) return 0.0f;
        __try { return *reinterpret_cast<float*>(weaponVData + off); }
        __except (EXCEPTION_EXECUTE_HANDLER) { return 0.0f; }
    }

    math::vector3 GetAimPunch(uintptr_t pawn) {
        math::vector3 out{};
        if (!pawn || !OffsetConfig::fields.m_pAimPunchServices || !g_getAimPunch) return out;

        uintptr_t services = 0;
        __try { services = *reinterpret_cast<uintptr_t*>(pawn + OffsetConfig::fields.m_pAimPunchServices); }
        __except (EXCEPTION_EXECUTE_HANDLER) { return out; }
        if (services < 0x10000) return out;

        using Fn = void(*)(uintptr_t, math::vector3*, unsigned);
        __try { reinterpret_cast<Fn>(g_getAimPunch)(services, &out, 0); }
        __except (EXCEPTION_EXECUTE_HANDLER) { out = {}; }
        return out;
    }

    bool HasSeedFunction() { return g_getTickViewAngles != 0; }

    uint32_t GetSpreadSeed(const math::vector3& angles, int tick) {
        if (!g_getTickViewAngles) return 0;
        using Fn = uint32_t(*)(void*, const math::vector3*, int);
        uint32_t result = 0;
        ++t_ownCallDepth;
        Crash::Beat("seedcall");
        __try { result = reinterpret_cast<Fn>(g_getTickViewAngles)(nullptr, &angles, tick); }
        __except (EXCEPTION_EXECUTE_HANDLER) { result = 0; }
        --t_ownCallDepth;
        return result;
    }

    Spread CalculateSpread(uint32_t seed, float accuracy, float spread,
        float recoilIndex, int itemDefIndex, int numBullets)
    {
        Spread out{};
        if (!g_calculateSpread) return out;

        // ABI note (verified by disassembling the callee at RVA 0xD1BC20 and its
        // only caller): the three float inputs are NOT passed in XMM0-2, they live
        // in the *memory* argument slots 5/6/7 right after the two output
        // pointers. Declaring them as floats made MSVC put them in XMM, so the
        // callee read stack garbage as the inaccuracy/recoil and then wrote the
        // per-pellet results through a garbage pointer (the crash).
        //
        // The callee writes one float per pellet into *both* output arrays, so the
        // arrays must be sized for the pellet count - a shotgun would otherwise
        // smash our stack. It also spins in a loop bounded by the recoil argument,
        // so a wild value there can hang the game; clamp it.
        struct Bits { static std::uint32_t of(float v) { std::uint32_t b = 0; std::memcpy(&b, &v, sizeof(b)); return b; } };

        int bullets = numBullets;
        if (bullets < 1) bullets = 1;
        if (bullets > 32) bullets = 32;

        float recoil = recoilIndex;
        if (!std::isfinite(recoil) || recoil < 0.0f) recoil = 0.0f;
        if (recoil > 20.0f) recoil = 20.0f;

        float outX[32]{};
        float outY[32]{};

        using Fn = void(*)(std::int16_t, int, int, std::uint32_t,
                           std::uint32_t, std::uint32_t, std::uint32_t,
                           float*, float*);
        Crash::Beat("calcspread");
        __try {
            reinterpret_cast<Fn>(g_calculateSpread)(
                static_cast<std::int16_t>(itemDefIndex), bullets, 0,
                static_cast<std::uint32_t>(seed + 1),
                Bits::of(accuracy), Bits::of(spread), Bits::of(recoil),
                outX, outY);
        }
        __except (EXCEPTION_EXECUTE_HANDLER) { out = {}; return out; }

        out.x = outX[0];
        out.y = outY[0];
        return out;
    }

    float Hitchance(float inaccuracy, float spread, float distance, float radius) {
        if (distance < 1.0f) return 1.0f;
        const float total = inaccuracy + spread;
        if (total <= 0.00001f) return 1.0f;

        // angular radius of the target circle seen from the eye
        const float targetAngle = std::atan2(std::max(radius, 1.0f), distance);

        // treat the spread as a uniform cone radius; the chance of being inside
        // the target circle is the area ratio, clamped
        const float ratio = targetAngle / total;
        return std::clamp(ratio * ratio, 0.0f, 1.0f);
    }

    // ---------------------------------------------------------------------
    //  No-spread (seed) solve
    // ---------------------------------------------------------------------
    static bool SpreadForSeed(std::uint32_t seed, float inaccuracy, float spread,
        float recoilIndex, int itemDefIndex, int numBullets, float& sx, float& sy)
    {
        struct Cache { std::uint32_t seed; float x; float y; bool valid; };
        static Cache cache[512]{};

        Cache& cached = cache[seed % 512u];
        if (cached.valid && cached.seed == seed) {
            sx = cached.x;
            sy = cached.y;
            return true;
        }

        const auto sp = CalculateSpread(seed, inaccuracy, spread, recoilIndex,
            itemDefIndex, numBullets);
        if (!std::isfinite(sp.x) || !std::isfinite(sp.y)) return false;

        cached = Cache{ seed, sp.x, sp.y, true };
        sx = sp.x;
        sy = sp.y;
        return true;
    }

    // Rebuild the bullet direction exactly the way the game does and return how far
    // the bullet passes from the aim point (perpendicular miss distance, world units).
    static float PredictedMiss(const math::vector3& angle, float sx, float sy,
        const math::vector3& eye, const math::vector3& point)
    {
        math::vector3 forward{}, right{}, up{};
        math::helpers::angle_vectors_left(angle, &forward, &right, &up);

        const math::vector3 dir = forward + right * sx + up * sy;
        const float len = dir.length();
        if (!std::isfinite(len) || len <= 1.0e-5f) return 1.0e9f;

        const math::vector3 unit = dir * (1.0f / len);
        const math::vector3 toPoint = point - eye;
        const float along = toPoint.dot(unit);
        if (along <= 1.0f) return 1.0e9f;

        return (toPoint - unit * along).length();
    }

    NoSpreadSolve SolveNoSpread(const math::vector3& aim, int tick,
        float inaccuracy, float spread, float recoilIndex,
        int itemDefIndex, int numBullets,
        const math::vector3& eye, const math::vector3& point, float radius)
    {
        NoSpreadSolve out{};

        // Nothing to cancel when the cone is already smaller than a pixel.
        if (inaccuracy + spread <= 0.0005f) {
            out.angle = aim;
            out.exact = true;
            out.ok = true;
            out.miss = 0.0f;
            return out;
        }
        if (!HasSeedFunction()) return out;

        math::vector3 dir = point - eye;
        const float dist = dir.length();
        if (dist < 1.0f) return out;
        dir = dir * (1.0f / dist);

        // 1) pick a pitch cell. The offset only changes with the 0.5 deg cell, so
        //    each cell gives us one fixed offset vector to work with.
        // 2) pick the roll that points that offset exactly at the required
        //    perpendicular direction (f + o has to be parallel to the eye->point
        //    ray). The roll is not hashed, so this never changes the seed.
        // 3) accept when the offset *magnitude* matches, which is the only thing
        //    the pitch cell cannot control - verified on the real bullet ray.
        // A cell only matches with ~2% probability, so a handful of yaw cells are
        // scanned as independent draws (~99.7% per shot, sub-millisecond).
        const float cone = std::max(0.0f, inaccuracy + spread);
        const float range = std::min(
            math::helpers::rad_to_deg(std::atan(cone * 3.0f)) + 3.0f, 45.0f);
        const float step = 0.37f;   // < 0.5 deg grid: every cell is sampled
        const int steps = static_cast<int>((2.0f * range) / step) + 1;
        const float accept = std::max(radius * 0.5f, 1.5f);

        static const float kYawOffsets[] = { 0.0f, 0.5f, -0.5f, 1.0f, -1.0f };

        std::uint32_t seen[160]{};
        std::uint64_t deadline = 0;
        const int probeBudget = 600;   // hard cap so a failing solve stays cheap

        for (float dy : kYawOffsets) {
            const float yaw = std::remainder(aim.y + dy, 360.0f);

            for (int i = 0; i <= steps; ++i) {
                const float pitch = aim.x - range + static_cast<float>(i) * step;
                if (pitch > 88.5f || pitch < -88.5f) continue;

                ++out.probes;
                if (out.probes > probeBudget) return out;
                if (deadline == 0) deadline = GetTickCount64() + 30;
                else if ((out.probes & 0x0F) == 0) {
                    Crash::Beat("solve:probe");
                    // hard time cap: never let a solve freeze a frame
                    if (GetTickCount64() > deadline) {
                        out.timedOut = true;
                        return out;
                    }
                }

                const math::vector3 probe{ pitch, yaw, 0.0f };
                const std::uint32_t seed = GetSpreadSeed(probe, tick);
                if (!seed) { ++out.emptySeeds; continue; }

                bool known = false;
                for (int k = 0; k < out.cells; ++k) if (seen[k] == seed) { known = true; break; }
                if (!known && out.cells < 160) seen[out.cells++] = seed;

                float sx = 0.0f;
                float sy = 0.0f;
                if (!SpreadForSeed(seed, inaccuracy, spread, recoilIndex,
                        itemDefIndex, numBullets, sx, sy)) continue;

                const float mag = std::sqrt(sx * sx + sy * sy);
                if (!std::isfinite(mag) || mag <= 1.0e-6f) continue;

                math::vector3 forward{}, right{}, up{};
                math::helpers::angle_vectors_left(probe, &forward, &right, &up);

                const float along = forward.dot(dir);
                const math::vector3 target = dir - forward * along;
                if (target.length_sqr() < 1.0e-12f) continue;   // already on it

                // Rotate the offset into the required direction. In the roll-0
                // basis the offset sits at atan2(sy, sx) and a roll of phi moves it
                // to (that angle - phi), so phi = beta - alpha.
                const float alpha = std::atan2(target.dot(up), target.dot(right));
                const float beta = std::atan2(sy, sx);
                const float roll = math::helpers::rad_to_deg(beta - alpha);

                const math::vector3 final{ pitch, yaw, roll };
                const float miss = PredictedMiss(final, sx, sy, eye, point);
                if (miss > accept) continue;

                out.angle = final;
                out.seed = seed;
                out.exact = true;
                out.ok = true;
                out.miss = miss;
                return out;
            }
        }

        return out;
    }
}