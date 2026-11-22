#pragma once
#include <cstdint>
#include "../../math/math.hpp"

namespace Accuracy {

    bool Initialize();
    void Shutdown();

    // True when the seed helper resolved (used for diagnostics).
    bool HasSeedFunction();

    // CS2 natives, resolved once at startup (never after hooks are installed)
    float GetInaccuracy(uintptr_t weapon);
    float GetSpread(uintptr_t weaponVData);
    math::vector3 GetAimPunch(uintptr_t pawn);
    uint32_t GetSpreadSeed(const math::vector3& angles, int tick);

    struct Spread {
        float x = 0.0f;
        float y = 0.0f;
    };
    Spread CalculateSpread(uint32_t seed, float accuracy, float spread,
        float recoilIndex, int itemDefIndex, int numBullets);

    // Analytic hitchance: probability the shot cone overlaps the hitbox circle.
    float Hitchance(float inaccuracy, float spread, float distance, float radius);

    // --- no-spread (seed) solve -------------------------------------------
    // The game derives the spread offset from SHA1(quantize(pitch), quantize(yaw),
    // tick) [0.5 degree grid, roll is not hashed] and applies it as
    //     dir = forward + right*x + up*y
    // so the roll can rotate the offset wherever we want without changing the seed.
    // This scans 0.5 degree pitch cells plus a few yaw cells, rotates each cell's
    // fixed offset onto the required direction with the roll, and keeps the first
    // candidate whose real bullet ray passes within `radius` of `point`.
    struct NoSpreadSolve {
        math::vector3 angle{};
        std::uint32_t seed = 0;
        int probes = 0;
        int cells = 0;
        int emptySeeds = 0;
        bool timedOut = false;
        bool exact = false;
        bool ok = false;
        float miss = -1.0f;
    };

    NoSpreadSolve SolveNoSpread(const math::vector3& aim, int tick,
        float inaccuracy, float spread, float recoilIndex,
        int itemDefIndex, int numBullets,
        const math::vector3& eye, const math::vector3& point, float radius);

    // --- observation of the game's own GetRandomSeed calls -----------------
    // The client hashes (angles, tick) into the spread seed when it predicts a
    // shot. Watching those calls tells us the exact tick and the exact angles
    // (including whether the roll survived) that the real shot uses.
    struct SeedCallSample {
        bool valid = false;
        int tick = 0;
        int tickBase = 0;
        math::vector3 angles{};
    };
    SeedCallSample GetLastSeedCall();
    // tick - tickbase as observed on the last game-side seed call (0 when unknown).
    int GetSeedTickBias();
}