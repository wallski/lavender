#pragma once
#include <cstdint>
#include <cstddef>

namespace SemiRage {

    struct Snapshot {
        bool  valid = false;
        int   tick = 0;

        bool  weaponValid = false;
        int   weaponDefIndex = 0;
        int   weaponType = 0;
        int   weaponGroup = -1;
        int   weaponDamage = 0;
        int   clip = 0;
        int   maxClip = 0;
        char  weaponName[48] = {};
        float accuracyPenalty = 0.0f;
        float recoilIndex = 0.0f;

        int   enemyCount = 0;
        int   controllerCount = 0;
        int   pawnCount = 0;

        bool  targetValid = false;
        int   targetHealth = 0;
        int   targetTeam = 0;
        float targetDistance = 0.0f;
        float targetAngle = 0.0f;
        bool  targetVisible = false;
        float targetSimTime = 0.0f;
        int   targetTick = 0;
        float targetVelocity[3] = {};
        float targetHead[3] = {};

        float minDamage = 0.0f;
        float minHitchance = 0.0f;

        float inaccuracy = 0.0f;
        float spread = 0.0f;
        bool  hitchanceValid = false;
        float hitchance = 0.0f;
        int   hitchanceHits = 0;
        int   hitchanceSamples = 0;
        float hitchanceMs = 0.0f;

        bool  penValid = false;
        float penDamage = 0.0f;
        int   penHitgroup = -1;
        bool  penPenetrated = false;

        bool  crosshairActive = false;
        bool  crosshairClear = false;
        bool  crosshairPenetrable = false;
        float crosshairDamage = 0.0f;
    };

    void Initialize();
    void Shutdown();

    bool IsDebug();
    void SetDebug(bool enabled);

    float GetMinDamage(int group);
    void SetMinDamage(int group, float value);

    float GetHitchance(int group);
    void SetHitchance(int group, float value);
    void ResetSettings();

    bool IsPenetrationCrosshairEnabled();
    void SetPenetrationCrosshairEnabled(bool enabled);
    float GetPenetrationCrosshairOpacity();
    void SetPenetrationCrosshairOpacity(float opacity);
    float* GetPenetrationCrosshairPenetrableColor();
    void SetPenetrationCrosshairPenetrableColor(const float color[4]);
    float* GetPenetrationCrosshairBlockedColor();
    void SetPenetrationCrosshairBlockedColor(const float color[4]);

    bool GetSnapshot(Snapshot& out);
    void BuildSummary(const Snapshot& snapshot, char* out, size_t outSize);
    void RenderOverlay();
    void RenderDebug();
}