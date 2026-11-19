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
        float targetDamage = 0.0f;
        int   targetHitgroup = -1;
        int   targetBone = -1;
        bool  targetPenetrated = false;
        bool  targetDamageOk = false;
        bool  targetHitchanceOk = false;

        bool  combatActive = false;
        bool  aimWriting = false;
        float aimError = 0.0f;
        float aimTolerance = 0.0f;
        bool  aimFired = false;
        bool  aimScoping = false;
        bool  aimStopping = false;
        bool  aimScoped = false;
        int   scopeCooldown = 0;
        float aimPunch[2] = {};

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

    bool IsEnabled();
    void SetEnabled(bool enabled);
    bool IsAutoWall();
    void SetAutoWall(bool enabled);
    int  GetShotDelay();
    void SetShotDelay(int ms);
    int  GetSmoothing();
    void SetSmoothing(int value);
    int  GetReactionTime();
    void SetReactionTime(int ms);
    uint32_t GetHitboxes();
    void SetHitboxes(uint32_t mask);
    bool IsAutoFire();
    void SetAutoFire(bool enabled);
    bool IsAutoScope();
    void SetAutoScope(bool enabled);
    bool IsAutoStop();
    void SetAutoStop(bool enabled);

    float GetMinDamage(int group);
    void SetMinDamage(int group, float value);

    float GetHitchance(int group);
    void SetHitchance(int group, float value);

    float GetFov(int group);
    void SetFov(int group, float value);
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