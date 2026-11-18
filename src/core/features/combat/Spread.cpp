#include "pch.h"
#include "Spread.h"
#include "../../memory/PatternScan.h"
#include "../../diagnostics/Log.h"
#include <cmath>

namespace Spread {

    static uintptr_t g_getInaccuracy = 0;
    static uintptr_t g_getSpread = 0;
    static uintptr_t g_calculateSpread = 0;
    static uintptr_t g_getTickViewAngles = 0;

    static uintptr_t ResolveRelCall(uintptr_t instr) {
        int32_t rel = 0;
        __try { rel = *reinterpret_cast<int32_t*>(instr + 1); }
        __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
        return instr + 5 + static_cast<intptr_t>(rel);
    }

    bool Initialize() {
        g_getInaccuracy = Memory::FindPattern("client.dll",
            "48 89 5C 24 ? 55 56 57 48 81 EC ? ? ? ? 44 0F 29 84 24");

        g_getSpread = Memory::FindPattern("client.dll",
            "48 63 91 40 1A 00 00 48 8B 81 88 03 00 00 85 D2 78 ? 48 83 FA 02 73 ? "
            "F3 0F 10 84 90 50 07 00 00");

        const uintptr_t calculateCall = Memory::FindPattern("client.dll",
            "0F 11 44 24 20 E8 ? ? ? ? 48 8D 85 B0 00 00 00");
        if (calculateCall) g_calculateSpread = ResolveRelCall(calculateCall + 5);

        g_getTickViewAngles = Memory::FindPattern("client.dll",
            "48 89 5C 24 08 57 48 81 EC F0 00 00 00 F3 0F 10 0A 48 8D 8C 24 10 01 00 00 "
            "41 8B D8 48 8B FA E8 ? ? ? ? F3 0F 10 4F 04");

        Log("[Spread] ready (inaccuracy=%d spread=%d calculate=%d seed=%d)\n",
            g_getInaccuracy != 0, g_getSpread != 0,
            g_calculateSpread != 0, g_getTickViewAngles != 0);

        return g_getInaccuracy != 0 && g_getSpread != 0 && g_calculateSpread != 0;
    }

    void Shutdown() {
        g_getInaccuracy = 0;
        g_getSpread = 0;
        g_calculateSpread = 0;
        g_getTickViewAngles = 0;
    }

    bool Ready() {
        return g_getInaccuracy != 0 && g_getSpread != 0 && g_calculateSpread != 0;
    }

    float GetInaccuracy(uintptr_t weapon) {
        if (!g_getInaccuracy || !weapon) return 0.0f;
        __try {
            return Memory::Call<float>(g_getInaccuracy, weapon,
                static_cast<float*>(nullptr), static_cast<float*>(nullptr));
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
            return 0.0f;
        }
    }

    float GetWeaponSpread(uintptr_t weapon) {
        if (!g_getSpread || !weapon) return 0.0f;
        __try {
            return Memory::Call<float>(g_getSpread, weapon);
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
            return 0.0f;
        }
    }

    uint32_t GetSeed(const Vec3& angles, int tick) {
        if (!g_getTickViewAngles) return 0;
        Vec3 copy = angles;
        __try {
            return Memory::Call<uint32_t>(g_getTickViewAngles,
                static_cast<void*>(nullptr), &copy, tick);
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
            return 0;
        }
    }

    void CalculateSpread(int itemDefIndex, int numBullets, int weaponMode,
        uint32_t seed, float inaccuracy, float spread, float recoilIndex,
        float* outX, float* outY)
    {
        if (!g_calculateSpread || !outX || !outY || numBullets < 1) return;

        for (int i = 0; i < numBullets; ++i) {
            outX[i] = 0.0f;
            outY[i] = 0.0f;
        }

        __try {
            Memory::Call<void>(g_calculateSpread,
                static_cast<int16_t>(itemDefIndex), numBullets, weaponMode, seed,
                inaccuracy, spread, recoilIndex, outX, outY);
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
            for (int i = 0; i < numBullets; ++i) {
                outX[i] = 0.0f;
                outY[i] = 0.0f;
            }
        }
    }

    void AngleVectors(const Vec3& angles, Vec3* forward, Vec3* right, Vec3* up) {
        constexpr float kDegToRad = 3.14159265359f / 180.0f;
        const float pitch = angles.x * kDegToRad;
        const float yaw = angles.y * kDegToRad;
        const float roll = angles.z * kDegToRad;

        const float sinPitch = sinf(pitch);
        const float cosPitch = cosf(pitch);
        const float sinYaw = sinf(yaw);
        const float cosYaw = cosf(yaw);
        const float sinRoll = sinf(roll);
        const float cosRoll = cosf(roll);

        if (forward) {
            forward->x = cosPitch * cosYaw;
            forward->y = cosPitch * sinYaw;
            forward->z = -sinPitch;
        }

        if (right) {
            right->x = -sinRoll * sinPitch * cosYaw + cosRoll * sinYaw;
            right->y = -sinRoll * sinPitch * sinYaw - cosRoll * cosYaw;
            right->z = -sinRoll * cosPitch;
        }

        if (up) {
            up->x = cosRoll * sinPitch * cosYaw + sinRoll * sinYaw;
            up->y = cosRoll * sinPitch * sinYaw - sinRoll * cosYaw;
            up->z = cosRoll * cosPitch;
        }
    }

    Vec3 BulletDirection(const Vec3& angles, float spreadX, float spreadY) {
        Vec3 forward, right, up;
        AngleVectors(angles, &forward, &right, &up);

        Vec3 direction = forward + right * spreadX + up * spreadY;
        return direction.Normalized();
    }
}