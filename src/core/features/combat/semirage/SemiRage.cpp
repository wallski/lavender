#include "pch.h"
#include "SemiRage.h"
#include "../CombatShared.h"
#include "../WeaponData.h"
#include "../Spread.h"
#include "../legit/rcs/Rcs.h"
#include "../legit/triggerbot/UsercmdLayout.h"
#include "../../movement/Movement.h"
#include "../../../../config/OffsetConfig.h"
#include "../../../../render/Renderer.h"
#include "../../../hooks/CreateMoveHook.h"
#include "../../../memory/Proto.h"
#include "../../../systems/cstypes.hpp"
#include "../../../systems/schemas/Schemas.h"
#include "../../../systems/systems.hpp"
#include "../../../systems/Tracing.h"
#include "../../../math/hash.hpp"
#include "../../../diagnostics/Log.h"
#include "imgui.h"
#include <cmath>
#include <chrono>
#include <mutex>
#include <cstdio>
#include <cstring>
#include <algorithm>
#include <vector>

namespace SemiRage {

    static std::mutex g_mtx;
    static Snapshot   g_snapshot;
    static volatile LONG g_debug = 0;
    static volatile LONG g_penCrosshair = 0;

    static constexpr int   kHeadBone = 7;
    static constexpr float kTickInterval = 0.015625f;
    static constexpr float kUnitToMeters = 0.01905f;
    static constexpr int   kGroupCount = 6;

    static const float kDefaultMinDamage[kGroupCount] = {
        25.0f, 20.0f, 30.0f, 15.0f, 50.0f, 25.0f
    };

    static const float kDefaultHitchance[kGroupCount] = {
        60.0f, 60.0f, 60.0f, 40.0f, 70.0f, 60.0f
    };

    static const float kDefaultFov[kGroupCount] = {
        20.0f, 25.0f, 30.0f, 20.0f, 15.0f, 20.0f
    };

    static float g_minDamage[kGroupCount] = {
        25.0f, 20.0f, 30.0f, 15.0f, 50.0f, 25.0f
    };
    static float g_hitchance[kGroupCount] = {
        60.0f, 60.0f, 60.0f, 40.0f, 70.0f, 60.0f
    };
    static float g_fov[kGroupCount] = {
        20.0f, 25.0f, 30.0f, 20.0f, 15.0f, 20.0f
    };

    static volatile LONG g_enabled = 0;
    static volatile LONG g_autoFire = 1;
    static volatile LONG g_autoScope = 1;
    static volatile LONG g_autoStop = 1;
    static volatile LONG g_autoWall = 1;
    static volatile LONG g_shotDelay = 0;
    static volatile LONG g_hitboxes = 1;
    static volatile LONG g_smoothing = 30;
    static volatile LONG g_reactionTime = 60;

    static int g_scopeCooldown = 0;
    static bool g_scopePressed = false;
    static int g_scopePressTick = -1;
    static int g_lastScopeTick = -1;
    static ULONGLONG g_lastFireMs = 0;
    static intptr_t g_lastFireCmd = -1;

    static uintptr_t g_aimPawn = 0;
    static ULONGLONG g_aimAcquireMs = 0;
    static intptr_t g_lastAimCmd = -1;
    static bool g_smoothedValid = false;
    static Vec3 g_smoothedAngles{};

    static constexpr float kStickyBonusDeg = 6.0f;
    static constexpr float kSmoothingBaseRate = 1080.0f;

    static bool      g_stopActive = false;
    static ULONGLONG g_stopStartMs = 0;
    static ULONGLONG g_stopReleaseUntilMs = 0;
    static constexpr ULONGLONG kStopHoldMs = 250;
    static constexpr ULONGLONG kStopReleaseMs = 400;

    static constexpr uint32_t HB_HEAD = 1u << 0;
    static constexpr uint32_t HB_NECK = 1u << 1;
    static constexpr uint32_t HB_CHEST = 1u << 2;
    static constexpr uint32_t HB_STOMACH = 1u << 3;
    static constexpr uint32_t HB_PELVIS = 1u << 4;
    static constexpr uint32_t HB_ARMS = 1u << 5;
    static constexpr uint32_t HB_LEGS = 1u << 6;

    struct PartBones {
        uint32_t bit;
        int      first;
        int      second;
    };

    static const PartBones kParts[] = {
        { HB_HEAD,    (int)cstypes::bone_ids::head,           -1 },
        { HB_NECK,    (int)cstypes::bone_ids::neck,           -1 },
        { HB_CHEST,   (int)cstypes::bone_ids::spine_2,        -1 },
        { HB_STOMACH, (int)cstypes::bone_ids::spine_1,        -1 },
        { HB_PELVIS,  (int)cstypes::bone_ids::pelvis,         -1 },
        { HB_ARMS,    (int)cstypes::bone_ids::left_shoulder,
                      (int)cstypes::bone_ids::right_shoulder },
        { HB_LEGS,    (int)cstypes::bone_ids::left_hip,
                      (int)cstypes::bone_ids::right_hip },
    };

    static bool FireDelayElapsed() {
        const int ms = (int)g_shotDelay;
        if (ms <= 0 || g_lastFireMs == 0) return true;
        return (GetTickCount64() - g_lastFireMs) >= (ULONGLONG)ms;
    }

    static void ResetStopCycle() {
        g_stopActive = false;
        g_stopStartMs = 0;
        g_stopReleaseUntilMs = 0;
    }

    static void ResetAimCycle() {
        g_aimPawn = 0;
        g_aimAcquireMs = 0;
        g_lastAimCmd = -1;
        g_lastFireCmd = -1;
        g_smoothedValid = false;
        g_smoothedAngles = Vec3();
    }

    static float SmoothingStepDegrees() {
        const int s = (int)g_smoothing;
        if (s <= 0) return 180.0f;

        const int clamped = s > 100 ? 100 : s;
        const float rate = kSmoothingBaseRate * powf(0.974f, (float)clamped);
        float step = rate * kTickInterval;
        if (step < 0.35f) step = 0.35f;
        return step;
    }

    static bool WeaponCycleReady(const WeaponData::Entry& weapon, ULONGLONG now) {
        if (weapon.clip == 0) return false;
        if (!FireDelayElapsed()) return false;
        if (g_lastFireMs != 0 && weapon.cycleTime > 0.0f) {
            const ULONGLONG cycleMs = (ULONGLONG)(weapon.cycleTime * 1000.0f);
            if (now - g_lastFireMs < cycleMs) return false;
        }
        return true;
    }

    static constexpr int kHitchanceSamples = 128;
    static constexpr int kMaxPellets = 16;
    static const float kDefaultPenetrableColor[4] = { 0.35f, 1.00f, 0.55f, 1.00f };
    static const float kDefaultBlockedColor[4] = { 1.00f, 0.30f, 0.30f, 1.00f };

    static float g_penCrosshairPenetrable[4] = { 0.35f, 1.00f, 0.55f, 1.00f };
    static float g_penCrosshairBlocked[4] = { 1.00f, 0.30f, 0.30f, 1.00f };
    static float g_penCrosshairOpacity = 1.0f;

    static bool IsUserPtr(uintptr_t p) {
        return p >= 0x10000 && p <= 0x00007FFFFFFFFFFFULL;
    }

    static uintptr_t ReadPtr(uintptr_t addr) {
        if (!IsUserPtr(addr)) return 0;
        __try { return *reinterpret_cast<uintptr_t*>(addr); }
        __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
    }

    static uint32_t ReadU32(uintptr_t addr) {
        if (!IsUserPtr(addr)) return 0;
        __try { return *reinterpret_cast<uint32_t*>(addr); }
        __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
    }

    static uint8_t ReadU8(uintptr_t addr) {
        if (!IsUserPtr(addr)) return 0;
        __try { return *reinterpret_cast<uint8_t*>(addr); }
        __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
    }

    static int ReadI32(uintptr_t addr) {
        if (!IsUserPtr(addr)) return 0;
        __try { return *reinterpret_cast<int*>(addr); }
        __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
    }

    static float ReadF32(uintptr_t addr) {
        if (!IsUserPtr(addr)) return 0.0f;
        __try { return *reinterpret_cast<float*>(addr); }
        __except (EXCEPTION_EXECUTE_HANDLER) { return 0.0f; }
    }

    static bool ReadBool(uintptr_t addr) {
        if (!IsUserPtr(addr)) return false;
        __try { return *reinterpret_cast<bool*>(addr); }
        __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    }

    static Vec3 ReadVec3(uintptr_t addr) {
        Vec3 v{};
        if (!IsUserPtr(addr)) return v;
        __try {
            v.x = *reinterpret_cast<float*>(addr + 0);
            v.y = *reinterpret_cast<float*>(addr + 4);
            v.z = *reinterpret_cast<float*>(addr + 8);
        }
        __except (EXCEPTION_EXECUTE_HANDLER) { v = Vec3(); }
        return v;
    }

    static uintptr_t GlobalVars() {
        return ReadPtr(OffsetConfig::globals.dwGlobalVars);
    }

    static int GlobalTick() {
        const uintptr_t gv = GlobalVars();
        if (!IsUserPtr(gv)) return 0;
        return ReadI32(gv + 0x44);
    }

    static bool ReadViewAngles(Vec3& out) {
        if (!OffsetConfig::globals.dwViewAngles) return false;
        out = ReadVec3(OffsetConfig::globals.dwViewAngles);
        return true;
    }

    static bool IsGameFocused() {
        HWND fg = GetForegroundWindow();
        if (!fg) return false;
        DWORD pid = 0;
        GetWindowThreadProcessId(fg, &pid);
        return pid == GetCurrentProcessId();
    }

    struct Candidate {
        uintptr_t pawn = 0;
        Vec3      aimPoint{};
        float     angle = 0.0f;
        float     distance = 0.0f;
        int       health = 0;
        int       team = 0;
    };

    struct PenResult {
        bool  hit = false;
        float damage = 0.0f;
        int   hitgroup = -1;
        int   hitbox = -1;
        bool  penetrated = false;
        int   hits = 0;
        bool  blocked = false;
        bool  badHitbox = false;
    };

    static Vec3 ForwardFromAngles(const Vec3& angles) {
        constexpr float kDegToRad = 3.14159265359f / 180.0f;
        const float pitch = angles.x * kDegToRad;
        const float yaw = angles.y * kDegToRad;
        return Vec3(cosf(pitch) * cosf(yaw),
            cosf(pitch) * sinf(yaw),
            -sinf(pitch));
    }

    static float HitgroupMultiplier(int hitgroup, float headshotMultiplier) {
        switch (hitgroup) {
        case 1: return headshotMultiplier;
        case 3: return 1.25f;
        case 6: return 0.75f;
        case 7: return 0.75f;
        default: break;
        }
        return 1.0f;
    }

    static void ScaleDamage(float& damage, int hitgroup, uintptr_t pawn, float armorRatio) {
        if (!IsUserPtr(pawn)) return;

        const int armor = ReadI32(pawn + OffsetConfig::fields.m_ArmorValue);
        if (armor <= 0) return;

        bool armored = false;
        if (hitgroup == 6 || hitgroup == 7) {
            armored = false;
        }
        else if (hitgroup == 1) {
            if (OffsetConfig::fields.m_pItemServices && OffsetConfig::fields.m_bHasHelmet) {
                const uintptr_t services = ReadPtr(pawn + OffsetConfig::fields.m_pItemServices);
                armored = IsUserPtr(services) && ReadBool(services + OffsetConfig::fields.m_bHasHelmet);
            }
        }
        else {
            armored = true;
        }

        if (!armored) return;

        constexpr float kArmorBonus = 0.5f;
        const float ratio = armorRatio * 0.5f;
        float healthDamage = damage * ratio;
        const float armorDamage = (damage - healthDamage) * kArmorBonus;
        if (armorDamage > (float)armor) {
            healthDamage = damage - (float)armor / kArmorBonus;
        }
        damage = healthDamage;
    }

    static bool RunAutowall(const Vec3& start, const Vec3& end, uintptr_t targetPawn,
        uintptr_t localPawn, int localTeam, const WeaponData::Entry& weapon, PenResult& out)
    {
        out = PenResult{};

        if (!WeaponData::IsGun(weapon) || weapon.damage <= 0 || weapon.range <= 0.0f) {
            return false;
        }

        Vec3 direction = end - start;
        const float length = direction.Length();
        if (length < 1.0f) return false;
        direction = direction * (1.0f / length);

        const math::vector3 traceStart(start.x, start.y, start.z);
        const math::vector3 traceDelta(direction.x * weapon.range,
            direction.y * weapon.range,
            direction.z * weapon.range);

        Tracing::Filter filter = Tracing::MakeFilter(localPawn, 0x1c300b, 3, 15);
        filter.v1[0] |= (int64_t)0x4000000000LL;
        filter.v6 |= 2;

        alignas(16) Tracing::TraceData trace{};
        Tracing::InitTraceData(&trace);
        trace.arrayPointer = &trace.elements;
        trace.hitArrayPointer = trace.hitElements;

        Tracing::SetupTrace(&trace, traceStart, traceDelta, filter, 4, true);

        int numHits = trace.numHits;
        if (numHits <= 0) return false;
        if (numHits > 8) numHits = 8;

        Tracing::BulletPenData bullet{};
        bullet.damage = (float)weapon.damage;
        bullet.penetration = weapon.penetration;
        bullet.rangeModifier = weapon.rangeModifier;
        bullet.tailLength = 0.0f;
        bullet.penetrationCount = 5;
        bullet.stopped = false;

        out.hits = numHits;

        bool penetrated = false;
        const uintptr_t hitArray = (uintptr_t)trace.hitArrayPointer;
        const uintptr_t surfaceArray = (uintptr_t)trace.arrayPointer;

        for (int i = 0; i < numHits; ++i) {
            auto* entry = reinterpret_cast<Tracing::BulletEntry*>(
                hitArray + (uintptr_t)i * sizeof(Tracing::BulletEntry));
            if (!entry) break;

            bullet.tailLength = trace.direction.length();

            if (Tracing::HandleBulletPenetration(&trace, &bullet, entry, localTeam, nullptr)) {
                out.blocked = true;
                break;
            }
            if (bullet.penetrationCount <= 0 || bullet.stopped) {
                out.blocked = true;
                break;
            }

            if (entry->flags & 1) {
                penetrated = true;
                if (entry->endFraction >= 1.0f) break;
                continue;
            }

            const uint16_t surfaceIndex = (uint16_t)(entry->surfaceEnd & 0x7fff);
            if (surfaceIndex >= 0x80) break;

            const uintptr_t surface = surfaceArray
                + (uintptr_t)surfaceIndex * sizeof(Tracing::TraceArrayElement);

            Tracing::Result result{};
            Tracing::InitGameTrace(&result);
            Tracing::GetTraceInfo(&trace, &result, entry->startFraction, (void*)surface);

            uintptr_t hitEntity = result.hitEntity;
            if (!IsUserPtr(hitEntity)) {
                const uint32_t handle = ReadU32(surface + 0x2c);
                if (handle && handle != 0xffffffff) {
                    hitEntity = CombatShared::GetEntityByHandle(handle);
                }
            }
            if (!IsUserPtr(hitEntity)) continue;

            if (ReadI32(hitEntity + OffsetConfig::fields.m_iHealth) <= 0) continue;
            if ((int)ReadU8(hitEntity + OffsetConfig::fields.m_iTeamNum) == localTeam) continue;
            if (targetPawn && hitEntity != targetPawn) continue;

            int hitgroup = -1;
            int hitbox = -1;
            if (IsUserPtr((uintptr_t)result.hitboxData)) {
                hitgroup = ReadI32((uintptr_t)result.hitboxData + 0x38);
                hitbox = ReadI32((uintptr_t)result.hitboxData + 0x40);
            }
            if (hitgroup < 1 || hitgroup > 8) {
                out.badHitbox = true;
                continue;
            }

            const Vec3 hitPos(result.endPos.x, result.endPos.y, result.endPos.z);
            const float travel = (hitPos - start).Length();
            const float distanceModifier = powf(weapon.rangeModifier, travel * 0.002f);
            float damage = bullet.damage * distanceModifier;

            damage *= HitgroupMultiplier(hitgroup, weapon.headshotMultiplier);
            ScaleDamage(damage, hitgroup, hitEntity, weapon.armorRatio);

            out.hit = true;
            out.damage = damage;
            out.hitgroup = hitgroup;
            out.hitbox = hitbox;
            out.penetrated = penetrated;
            return true;
        }

        return false;
    }

    static bool RunWallPen(const Vec3& start, const Vec3& end, uintptr_t localPawn,
        int localTeam, const WeaponData::Entry& weapon, float& outDamage)
    {
        outDamage = 0.0f;

        if (!WeaponData::IsGun(weapon) || weapon.damage <= 0 || weapon.penetration <= 0.0f) {
            return false;
        }

        Vec3 direction = end - start;
        const float length = direction.Length();
        if (length < 1.0f) return false;
        direction = direction * (1.0f / length);

        const math::vector3 traceStart(start.x, start.y, start.z);
        const math::vector3 traceDelta(direction.x * weapon.range,
            direction.y * weapon.range,
            direction.z * weapon.range);

        Tracing::Filter filter = Tracing::MakeFilter(localPawn, 0x1c300b, 3, 15);
        filter.v1[0] |= (int64_t)0x4000000000LL;
        filter.v6 |= 2;

        alignas(16) Tracing::TraceData trace{};
        Tracing::InitTraceData(&trace);
        trace.arrayPointer = &trace.elements;
        trace.hitArrayPointer = trace.hitElements;

        Tracing::SetupTrace(&trace, traceStart, traceDelta, filter, 4, true);

        int numHits = trace.numHits;
        if (numHits <= 0) return false;
        if (numHits > 8) numHits = 8;

        Tracing::BulletPenData bullet{};
        bullet.damage = (float)weapon.damage;
        bullet.penetration = weapon.penetration;
        bullet.rangeModifier = weapon.rangeModifier;
        bullet.penetrationCount = 5;
        bullet.stopped = false;

        const uintptr_t hitArray = (uintptr_t)trace.hitArrayPointer;

        bool penetrated = false;
        float exitFraction = 0.0f;

        for (int i = 0; i < numHits; ++i) {
            auto* entry = reinterpret_cast<Tracing::BulletEntry*>(
                hitArray + (uintptr_t)i * sizeof(Tracing::BulletEntry));
            if (!entry) break;

            bullet.tailLength = trace.direction.length();

            if (Tracing::HandleBulletPenetration(&trace, &bullet, entry, localTeam, nullptr)) {
                return false;
            }
            if (bullet.penetrationCount <= 0 || bullet.stopped) {
                return false;
            }

            penetrated = true;
            if (entry->endFraction > exitFraction) exitFraction = entry->endFraction;

            if (entry->flags & 1) {
                if (entry->endFraction >= 1.0f) break;
                continue;
            }
        }

        if (!penetrated) return false;

        const float distanceModifier = powf(weapon.rangeModifier, length * exitFraction * 0.002f);
        outDamage = bullet.damage * distanceModifier;
        return outDamage > 0.0f;
    }

    static bool EvaluateCrosshair(const Vec3& start, const Vec3& end, uintptr_t localPawn,
        int localTeam, const WeaponData::Entry& weapon, bool& outClear, float& outDamage)
    {
        outClear = false;
        outDamage = 0.0f;

        if (!WeaponData::IsGun(weapon) || weapon.damage <= 0 || weapon.range <= 0.0f) {
            return false;
        }

        Tracing::Filter filter = Tracing::MakeFilter(localPawn, 0x1c300b, 3, 15);
        const Tracing::Result hit = Tracing::Trace(
            math::vector3(start.x, start.y, start.z),
            math::vector3(end.x, end.y, end.z), filter);

        if (hit.fraction >= 0.97f) {
            outClear = true;
            return true;
        }

        const uintptr_t entity = hit.hitEntity;
        if (IsUserPtr(entity)) {
            const char* schema = CombatShared::GetSchemaName(entity);
            if (schema && strstr(schema, "PlayerPawn")) {
                const int health = ReadI32(entity + OffsetConfig::fields.m_iHealth);
                const int lifeState = (int)ReadU8(entity + OffsetConfig::fields.m_lifeState);
                if (health > 0 && health <= 100 && lifeState == 0) {
                    outClear = true;
                    return true;
                }
            }
        }

        return RunWallPen(start, end, localPawn, localTeam, weapon, outDamage);
    }

    static bool BuildCandidate(uintptr_t pawn, const Vec3& localEye, const Vec3& view,
        Candidate& out)
    {
        if (!IsUserPtr(pawn)) return false;

        const int health = ReadI32(pawn + OffsetConfig::fields.m_iHealth);
        if (health <= 0) return false;

        const int lifeState = (int)ReadU8(pawn + OffsetConfig::fields.m_lifeState);
        if (lifeState != 0) return false;

        const uintptr_t node = ReadPtr(pawn + OffsetConfig::fields.m_pGameSceneNode);
        if (!IsUserPtr(node)) return false;
        if (ReadBool(node + OffsetConfig::fields.m_bDormant)) return false;

        Vec3 eye;
        if (!CombatShared::GetEyePosition(pawn, eye)) return false;

        Vec3 aimPoint;
        if (!CombatShared::GetBonePosition(pawn, kHeadBone, aimPoint)) {
            aimPoint = eye;
        }

        out.pawn = pawn;
        out.aimPoint = aimPoint;
        out.health = health;
        out.team = (int)ReadU8(pawn + OffsetConfig::fields.m_iTeamNum);
        out.distance = (eye - localEye).Length() * kUnitToMeters;
        out.angle = CombatShared::AngleDistance(view,
            CombatShared::CalculateAngle(localEye, aimPoint));

        return true;
    }

    static bool ResolveBonePoint(uintptr_t pawn, int bone, Vec3& out) {
        return CombatShared::GetBonePosition(pawn, bone, out);
    }

    struct HitchanceResult {
        bool  valid = false;
        int   hits = 0;
        int   samples = 0;
        float percent = 0.0f;
        float inaccuracy = 0.0f;
        float spread = 0.0f;
        float elapsedMs = 0.0f;
    };

    static void ComputeHitchance(const Vec3& eye, const Vec3& aimPoint,
        uintptr_t targetPawn, uintptr_t localPawn,
        const WeaponData::Entry& weapon, HitchanceResult& out)
    {
        out = HitchanceResult{};
        if (!Spread::Ready() || !IsUserPtr(targetPawn) || !IsUserPtr(localPawn)) return;
        if (!WeaponData::IsGun(weapon)) return;

        out.inaccuracy = Spread::GetInaccuracy(weapon.weapon);
        out.spread = Spread::GetWeaponSpread(weapon.weapon);

        const Vec3 aim = CombatShared::CalculateAngle(eye, aimPoint);
        const float total = out.inaccuracy + out.spread;

        out.valid = true;
        out.samples = kHitchanceSamples;

        if (total < 0.0001f) {
            out.hits = kHitchanceSamples;
            out.percent = 100.0f;
            return;
        }

        const auto startTime = std::chrono::steady_clock::now();

        Vec3 forward, right, up;
        Spread::AngleVectors(aim, &forward, &right, &up);

        Tracing::Filter filter = Tracing::MakeFilter(localPawn, 0x1c300b, 3, 15);
        const float range = weapon.range > 0.0f ? weapon.range : 8192.0f;

        int pellets = weapon.numBullets;
        if (pellets < 1) pellets = 1;
        if (pellets > kMaxPellets) pellets = kMaxPellets;

        int hits = 0;
        for (int i = 0; i < kHitchanceSamples; ++i) {
            float spreadX[kMaxPellets] = {};
            float spreadY[kMaxPellets] = {};
            Spread::CalculateSpread(weapon.defIndex, pellets, weapon.weaponMode,
                (uint32_t)(i + 1), out.inaccuracy, out.spread,
                weapon.recoilIndex, spreadX, spreadY);

            const Vec3 direction =
                (forward + right * spreadX[0] + up * spreadY[0]).Normalized();

            const Tracing::Result result = Tracing::Trace(
                math::vector3(eye.x, eye.y, eye.z),
                math::vector3(eye.x + direction.x * range,
                    eye.y + direction.y * range,
                    eye.z + direction.z * range),
                filter);

            if (result.hitEntity == targetPawn) hits++;
        }

        const auto endTime = std::chrono::steady_clock::now();
        out.elapsedMs = std::chrono::duration<float, std::milli>(endTime - startTime).count();
        out.hits = hits;
        out.percent = (float)hits * 100.0f / (float)kHitchanceSamples;
    }

    static constexpr uintptr_t kBtnAttack = 1ull << 0;
    static constexpr uintptr_t kBtnAttack2 = 1ull << 11;

    static float ClampPitch(float pitch) {
        if (pitch > 89.0f) return 89.0f;
        if (pitch < -89.0f) return -89.0f;
        return pitch;
    }

    static Vec3 StepAnglesToward(const Vec3& from, const Vec3& to, float maxStep) {
        float dPitch = to.x - from.x;
        float dYaw = to.y - from.y;
        while (dYaw > 180.0f) dYaw -= 360.0f;
        while (dYaw < -180.0f) dYaw += 360.0f;

        const float dist = sqrtf(dPitch * dPitch + dYaw * dYaw);
        if (!std::isfinite(dist) || dist <= maxStep || dist < 0.0001f) {
            return to;
        }

        const float t = maxStep / dist;
        Vec3 out(from.x + dPitch * t, from.y + dYaw * t, 0.0f);
        CombatShared::NormalizeAngles(out);
        out.x = ClampPitch(out.x);
        return out;
    }

    static proto::base_usercmd_pb* CommandBase(UsercmdLayout* cmd) {
        if (!cmd) return nullptr;
        const uintptr_t raw = reinterpret_cast<uintptr_t>(cmd->pb.base);
        if (raw < 0x10000) return nullptr;
        return reinterpret_cast<proto::base_usercmd_pb*>(raw + proto::message_impl_offset);
    }

    static void WriteAngles(UsercmdLayout* cmd, const Vec3& angles) {
        if (OffsetConfig::globals.dwViewAngles) {
            __try {
                *reinterpret_cast<Vec3*>(OffsetConfig::globals.dwViewAngles) = angles;
            }
            __except (EXCEPTION_EXECUTE_HANDLER) {}
        }

        proto::base_usercmd_pb* base = CommandBase(cmd);
        if (!base) return;

        __try {
            if (!base->m_viewangles) return;
            proto::msg_qangle* va = proto::impl_ptr<proto::msg_qangle>(base->m_viewangles);
            if (!va) return;
            base->m_has_bits.set(0x4u);
            va->set_x(angles.x);
            va->set_y(angles.y);
            va->set_z(0.0f);
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {}
    }

    static bool WeaponHasScope(const WeaponData::Entry& weapon) {
        if (weapon.weaponType == 5) return true;
        return weapon.defIndex == 8 || weapon.defIndex == 13;
    }

    static Vec3 ReadLocalVelocity(uintptr_t pawn) {
        if (!OffsetConfig::fields.m_vecAbsVelocity) return Vec3();
        return ReadVec3(pawn + OffsetConfig::fields.m_vecAbsVelocity);
    }

    static void ApplyCounterStrafe(UsercmdLayout* cmd, proto::base_usercmd_pb* base,
        uintptr_t localPawn, float viewYaw)
    {
        if (!cmd || !base || !IsUserPtr(localPawn)) return;

        const int flags = ReadI32(localPawn + OffsetConfig::fields.m_fFlags);
        if ((flags & 1) == 0) return;

        const Vec3 velocity = ReadLocalVelocity(localPawn);
        const float speed = sqrtf(velocity.x * velocity.x + velocity.y * velocity.y);
        if (speed < 1.0f) {
            base->set_forwardmove(0.0f);
            base->set_leftmove(0.0f);
            return;
        }

        constexpr float kRadToDeg = 180.0f / 3.14159265359f;
        constexpr float kDegToRad = 3.14159265359f / 180.0f;

        const float targetYaw = atan2f(-velocity.y, -velocity.x) * kRadToDeg;

        float delta = targetYaw - viewYaw;
        while (delta > 180.0f) delta -= 360.0f;
        while (delta < -180.0f) delta += 360.0f;

        const float rad = delta * kDegToRad;
        base->set_forwardmove(cosf(rad));
        base->set_leftmove(sinf(rad));
    }

    static void RunCombat(UsercmdLayout* cmd, Snapshot& snap, const Candidate& target,
        const WeaponData::Entry& weapon, const PenResult& pen, const HitchanceResult& hc,
        const Vec3& eye, const Vec3& view, uintptr_t localPawn, int localTeam)
    {
        if (!cmd) return;

        proto::base_usercmd_pb* base = CommandBase(cmd);
        if (!base) return;

        Vec3 desired = CombatShared::CalculateAngle(eye, target.aimPoint);

        float punchPitch = 0.0f;
        float punchYaw = 0.0f;
        if (Rcs::GetPunch(punchPitch, punchYaw)) {
            desired.x -= punchPitch;
            desired.y -= punchYaw;
            snap.aimPunch[0] = punchPitch;
            snap.aimPunch[1] = punchYaw;
        }

        CombatShared::NormalizeAngles(desired);
        desired.x = ClampPitch(desired.x);
        if (!std::isfinite(desired.x) || !std::isfinite(desired.y)) return;

        const float distanceUnits = (target.aimPoint - eye).Length();
        float tolerance = atan2f(3.6f, distanceUnits > 1.0f ? distanceUnits : 1.0f)
            * (180.0f / 3.14159265359f);
        if (tolerance < 0.25f) tolerance = 0.25f;
        if (tolerance > 6.0f) tolerance = 6.0f;
        tolerance += 0.35f;

        const ULONGLONG now = GetTickCount64();
        const intptr_t cmdNum = cmd->command_number;
        const bool newCommand = (cmdNum != g_lastAimCmd);
        if (newCommand) g_lastAimCmd = cmdNum;

        if (g_aimPawn != target.pawn) {
            g_aimPawn = target.pawn;
            g_aimAcquireMs = now;
            g_smoothedValid = false;
        }

        const int reactionMs = (int)g_reactionTime;
        const bool reactionDone = reactionMs <= 0
            || now - g_aimAcquireMs >= (ULONGLONG)reactionMs;

        Vec3 aimView = view;
        bool wrote = false;

        if (reactionDone) {
            if (newCommand) {
                const Vec3 base = g_smoothedValid ? g_smoothedAngles : view;
                g_smoothedAngles = StepAnglesToward(base, desired, SmoothingStepDegrees());
                g_smoothedValid = true;
            }
            else if (!g_smoothedValid) {
                g_smoothedAngles = view;
                g_smoothedValid = true;
            }

            aimView = g_smoothedAngles;
            WriteAngles(cmd, aimView);
            Rcs::SetSuppressed(true);
            wrote = true;
        }

        const float error = CombatShared::AngleDistance(aimView, desired);

        const int group = snap.weaponGroup;
        const bool damageOk = pen.hit && pen.damage >= GetMinDamage(group);
        const bool hitchanceOk = !hc.valid
            || !snap.targetVisible
            || hc.percent >= GetHitchance(group);

        snap.aimWriting = wrote;
        snap.aimError = error;
        snap.aimTolerance = tolerance;
        snap.targetDamageOk = damageOk;
        snap.targetHitchanceOk = hitchanceOk;

        const bool wantsScope = (g_autoScope != 0) && WeaponHasScope(weapon);
        const bool scoped = OffsetConfig::fields.m_bIsScoped
            && ReadBool(localPawn + OffsetConfig::fields.m_bIsScoped);

        snap.aimScoped = scoped;
        snap.scopeCooldown = g_scopeCooldown;

        const bool returning = Movement::IsQuickPeekReturning();

        if (!g_autoStop) {
            ResetStopCycle();
        }

        if (g_stopActive && returning) {
            g_stopActive = false;
            g_stopStartMs = 0;
        }

        if (g_stopActive && now - g_stopStartMs >= kStopHoldMs) {
            g_stopActive = false;
            g_stopStartMs = 0;
            g_stopReleaseUntilMs = now + kStopReleaseMs;
        }

        const float stopLead = tolerance * 2.0f + SmoothingStepDegrees() * 2.0f;
        const bool stopReady = g_autoStop != 0 && !returning && wrote
            && damageOk && error <= stopLead && WeaponCycleReady(weapon, now);

        if (!g_stopActive && stopReady && now >= g_stopReleaseUntilMs) {
            g_stopActive = true;
            g_stopStartMs = now;
        }

        if (g_stopActive) {
            ApplyCounterStrafe(cmd, base, localPawn, aimView.y);
            snap.aimStopping = true;
        }

        if (wantsScope && !scoped) {
            if (g_scopeCooldown == 0) {
                cmd->buttons.value |= kBtnAttack2;
                cmd->buttons.value_changed |= kBtnAttack2;
                g_scopePressed = true;
                g_scopePressTick = snap.tick;
                g_scopeCooldown = 8;

                if (g_debug != 0) {
                    LogFile("[SemiRage] scope press t=%d weapon=%s btn=0x%llX\n",
                        snap.tick, snap.weaponName,
                        (unsigned long long)cmd->buttons.value);
                }
            }
            snap.aimScoping = true;
            return;
        }

        const bool fireBase = g_autoFire != 0 && wrote && damageOk
            && error <= tolerance && weapon.clip != 0
            && g_scopeCooldown == 0 && FireDelayElapsed();

        if (fireBase && hitchanceOk) {
            cmd->buttons.value |= kBtnAttack;
            snap.aimFired = true;
            g_stopActive = false;
            g_stopStartMs = 0;

            if (g_lastFireCmd != cmdNum) {
                g_lastFireCmd = cmdNum;
                g_lastFireMs = now;
                g_stopReleaseUntilMs = g_lastFireMs + kStopReleaseMs;
                Movement::RequestQuickPeekReturn();

                if (g_debug != 0) {
                    LogFile("[SemiRage] fire t=%d dmg=%.1f hc=%.0f%% err=%.2f/%.2f "
                        "vis=%d\n",
                        snap.tick, pen.damage, hc.valid ? hc.percent : -1.0f,
                        error, tolerance, snap.targetVisible ? 1 : 0);
                }
            }
        }
    }

    static void BuildSnapshot(UsercmdLayout* cmd) {
        Snapshot snap{};
        snap.tick = GlobalTick();

        Rcs::SetSuppressed(false);

        if (g_scopePressed && cmd
            && (snap.tick != g_scopePressTick || g_enabled == 0)) {
            cmd->buttons.value &= ~kBtnAttack2;
            cmd->buttons.value_changed |= kBtnAttack2;
            g_scopePressed = false;
        }

        const uintptr_t localPawn = CombatShared::GetLocalPawn();
        if (!IsUserPtr(localPawn)) {
            ResetAimCycle();
            std::lock_guard<std::mutex> lock(g_mtx);
            g_snapshot = snap;
            return;
        }

        const bool alive = ReadI32(localPawn + OffsetConfig::fields.m_iHealth) > 0
            && (int)ReadU8(localPawn + OffsetConfig::fields.m_lifeState) == 0;

        const bool armed = alive
            && (g_enabled != 0)
            && !Renderer::IsMenuOpen()
            && IsGameFocused();

        snap.valid = true;

        if (!armed) {
            g_scopeCooldown = 0;
            ResetStopCycle();
            ResetAimCycle();
        }
        else if (g_scopeCooldown > 0 && snap.tick != g_lastScopeTick) {
            g_scopeCooldown--;
        }
        g_lastScopeTick = snap.tick;

        WeaponData::Entry weapon;
        if (WeaponData::ReadActive(weapon)) {
            snap.weaponValid = true;
            snap.weaponDefIndex = weapon.defIndex;
            snap.weaponType = weapon.weaponType;
            snap.weaponGroup = (int)WeaponData::Group(weapon);
            snap.minDamage = GetMinDamage(snap.weaponGroup);
            snap.minHitchance = GetHitchance(snap.weaponGroup);
            snap.weaponDamage = weapon.damage;
            snap.clip = weapon.clip;
            snap.maxClip = weapon.maxClip;
            snap.accuracyPenalty = weapon.accuracyPenalty;
            snap.recoilIndex = weapon.recoilIndex;
            snprintf(snap.weaponName, sizeof(snap.weaponName), "%s", weapon.name);
        }

        Vec3 localEye;
        Vec3 view;
        if (!CombatShared::GetEyePosition(localPawn, localEye) || !ReadViewAngles(view)) {
            ResetStopCycle();
            ResetAimCycle();
            std::lock_guard<std::mutex> lock(g_mtx);
            g_snapshot = snap;
            return;
        }

        const int localTeam = (int)ReadU8(localPawn + OffsetConfig::fields.m_iTeamNum);

        const bool haveGun = snap.weaponValid && WeaponData::IsGun(weapon);
        const bool active = armed && haveGun;

        if (!active) {
            ResetStopCycle();
            ResetAimCycle();
        }

        snap.combatActive = armed;

        std::vector<Candidate> candidates;
        candidates.reserve(16);

        int enemies = 0;
        int controllers = 0;
        int pawns = 0;

        auto considerPawn = [&](uintptr_t pawn) {
            if (!IsUserPtr(pawn) || pawn == localPawn) return;
            pawns++;

            Candidate candidate;
            if (!BuildCandidate(pawn, localEye, view, candidate)) return;
            if (candidate.team == localTeam) return;

            enemies++;
            candidates.push_back(candidate);
        };

        auto considerController = [&](uintptr_t controller) {
            if (!IsUserPtr(controller)) return;

            const uint32_t handle = ReadU32(controller + OffsetConfig::fields.m_hPlayerPawn);
            if (!handle || handle == 0xffffffff) return;

            controllers++;
            considerPawn(CombatShared::GetEntityByHandle(handle));
        };

        for (const auto& c : systems::g_entities.get_by_type(
            systems::entities::type::player)) {
            considerController(c.ptr);
        }

        if (enemies == 0) {
            for (int i = 0; i < 64; i++) {
                const uintptr_t entity = CombatShared::GetEntityByIndex(i);
                if (!IsUserPtr(entity)) continue;

                const char* schema = CombatShared::GetSchemaName(entity);
                if (!schema || !strstr(schema, "PlayerController")) continue;

                considerController(entity);
            }
        }

        snap.enemyCount = enemies;
        snap.controllerCount = controllers;
        snap.pawnCount = pawns;

        const int group = snap.weaponGroup;

        if (haveGun && (g_debug != 0 || g_penCrosshair != 0)) {
            const Vec3 forward = ForwardFromAngles(view);
            const Vec3 endPoint = localEye + forward * weapon.range;

            PenResult pen;
            RunAutowall(localEye, endPoint, 0, localPawn, localTeam, weapon, pen);

            if (g_debug != 0) {
                snap.penValid = pen.hit;
                snap.penDamage = pen.damage;
                snap.penHitgroup = pen.hitgroup;
                snap.penPenetrated = pen.penetrated;
            }

            if (g_penCrosshair != 0) {
                snap.crosshairActive = true;

                bool clear = false;
                float wallDamage = 0.0f;
                const bool penetrable = EvaluateCrosshair(localEye, endPoint,
                    localPawn, localTeam, weapon, clear, wallDamage);

                snap.crosshairClear = clear;
                snap.crosshairPenetrable = clear || penetrable;
                snap.crosshairDamage = wallDamage;
            }
        }

        const uintptr_t stickyPawn = g_aimPawn;
        std::sort(candidates.begin(), candidates.end(),
            [stickyPawn](const Candidate& a, const Candidate& b) {
                const float ka = a.angle - (a.pawn == stickyPawn ? kStickyBonusDeg : 0.0f);
                const float kb = b.angle - (b.pawn == stickyPawn ? kStickyBonusDeg : 0.0f);
                return ka < kb;
            });

        Candidate best{};
        PenResult targetPen{};
        HitchanceResult targetHc{};
        bool bestVisible = false;

        const float fovLimit = active ? GetFov(group) : 180.0f;
        const float minDamage = GetMinDamage(group);
        const bool allowWallbang = g_autoWall != 0;

        int evaluated = 0;
        int partBudget = 24;
        char candLog[512] = {};
        size_t candLogLen = 0;
        const uint32_t hitboxMask = (uint32_t)g_hitboxes;
        int bestBone = -1;

        for (const auto& candidate : candidates) {
            if (candidate.angle > fovLimit + 10.0f) break;
            if (evaluated >= 6) break;

            const int candIndex = evaluated;
            evaluated++;

            bool found = false;
            PenResult chosenPen{};
            Vec3 chosenPoint = candidate.aimPoint;
            int chosenBone = -1;
            bool chosenVisible = false;
            float chosenAngle = candidate.angle;
            int partAttempts = 0;

            for (const auto& part : kParts) {
                if (!(hitboxMask & part.bit)) continue;
                if (partBudget <= 0) break;

                const int bones[2] = { part.first, part.second };
                const int boneCount = part.second >= 0 ? 2 : 1;

                for (int bi = 0; bi < boneCount && !found; ++bi) {
                    if (partBudget <= 0) break;
                    const int bone = bones[bi];
                    Vec3 point;
                    if (!ResolveBonePoint(candidate.pawn, bone, point)) continue;

                    partAttempts++;
                    partBudget--;

                    PenResult pen;
                    if (haveGun) {
                        RunAutowall(localEye, point, candidate.pawn,
                            localPawn, localTeam, weapon, pen);
                    }

                    const bool visible = CombatShared::IsVisible(
                        localEye, point, localPawn, candidate.pawn);
                    const float angle = CombatShared::AngleDistance(view,
                        CombatShared::CalculateAngle(localEye, point));

                    if (active && angle > fovLimit) continue;
                    if (active) {
                        if (!pen.hit || pen.damage < minDamage) continue;
                        if (!allowWallbang && !visible) continue;
                    }

                    chosenPen = pen;
                    chosenPoint = point;
                    chosenBone = bone;
                    chosenVisible = visible;
                    chosenAngle = angle;
                    found = true;
                }

                if (found) break;
            }

            if (g_debug != 0 && candLogLen + 128 < sizeof(candLog)) {
                if (found) {
                    candLogLen += snprintf(candLog + candLogLen,
                        sizeof(candLog) - candLogLen,
                        " c%d[bone=%d a=%.1f v=%d p=%d dm=%.0f hg=%d n=%d blk=%d bad=%d]",
                        candIndex, chosenBone, chosenAngle,
                        chosenVisible ? 1 : 0, chosenPen.hit ? 1 : 0,
                        chosenPen.damage, chosenPen.hitgroup,
                        chosenPen.hits, chosenPen.blocked ? 1 : 0,
                        chosenPen.badHitbox ? 1 : 0);
                }
                else {
                    candLogLen += snprintf(candLog + candLogLen,
                        sizeof(candLog) - candLogLen,
                        " c%d[parts=%d none]", candIndex, partAttempts);
                }
            }

            if (!found) continue;

            best = candidate;
            best.aimPoint = chosenPoint;
            best.angle = chosenAngle;
            targetPen = chosenPen;
            bestVisible = chosenVisible;
            bestBone = chosenBone;
            break;
        }

        if (!best.pawn) {
            ResetStopCycle();
            ResetAimCycle();
            std::lock_guard<std::mutex> lock(g_mtx);
            g_snapshot = snap;
            return;
        }

        const uint32_t velOff = SCHEMA("C_BaseEntity", "m_vecVelocity"_hash);
        const uint32_t simTimeOff = SCHEMA("C_BaseEntity", "m_flSimulationTime"_hash);

        const Vec3 velocity = velOff ? ReadVec3(best.pawn + velOff) : Vec3();
        const float simTime = simTimeOff ? ReadF32(best.pawn + simTimeOff) : 0.0f;

        snap.targetValid = true;
        snap.targetHealth = best.health;
        snap.targetTeam = best.team;
        snap.targetDistance = best.distance;
        snap.targetAngle = best.angle;
        snap.targetSimTime = simTime;
        snap.targetTick = simTime > 0.0f
            ? (int)(simTime / kTickInterval + 0.5f) : 0;
        snap.targetVelocity[0] = velocity.x;
        snap.targetVelocity[1] = velocity.y;
        snap.targetVelocity[2] = velocity.z;
        snap.targetHead[0] = best.aimPoint.x;
        snap.targetHead[1] = best.aimPoint.y;
        snap.targetHead[2] = best.aimPoint.z;

        snap.targetDamage = targetPen.damage;
        snap.targetHitgroup = targetPen.hitgroup;
        snap.targetBone = bestBone;
        snap.targetPenetrated = targetPen.penetrated;
        snap.targetVisible = bestVisible;

        if (haveGun && bestVisible && (active || g_debug != 0)) {
            ComputeHitchance(localEye, best.aimPoint, best.pawn,
                localPawn, weapon, targetHc);
        }

        if (targetHc.valid) {
            snap.hitchanceValid = true;
            snap.hitchance = targetHc.percent;
            snap.hitchanceHits = targetHc.hits;
            snap.hitchanceSamples = targetHc.samples;
            snap.inaccuracy = targetHc.inaccuracy;
            snap.spread = targetHc.spread;
            snap.hitchanceMs = targetHc.elapsedMs;
        }

        if (active) {
            RunCombat(cmd, snap, best, weapon, targetPen, targetHc,
                localEye, view, localPawn, localTeam);
        }

        if (g_debug != 0 && armed) {
            LogFile("[SemiRage] t=%d arm=%d gun=%s def=%d type=%d grp=%d clip=%d/%d "
                "acc=%.4f rec=%.3f md=%.0f mhc=%.0f fov=%.0f wall=%d | "
                "cand=%d eval=%d | hp=%d d=%.1fm a=%.2f vis=%d pen=%d dmg=%.1f hg=%d bone=%d "
                "n=%d blk=%d bad=%d | hc=%d %.0f%% %d/%d inacc=%.4f spr=%.4f %.2fms | "
                "aim e=%.2f/%.2f punch=%.2f/%.2f fire=%d scope=%d scoped=%d cd=%d "
                "stop=%d | btn=0x%llX/%llX |%s\n",
                snap.tick, armed ? 1 : 0,
                snap.weaponValid ? snap.weaponName : "none",
                snap.weaponDefIndex, snap.weaponType, group,
                snap.clip, snap.maxClip, snap.accuracyPenalty, snap.recoilIndex,
                minDamage, GetHitchance(group), fovLimit, allowWallbang ? 1 : 0,
                (int)candidates.size(), evaluated,
                snap.targetHealth, snap.targetDistance, snap.targetAngle,
                snap.targetVisible ? 1 : 0, snap.targetPenetrated ? 1 : 0,
                snap.targetDamage, snap.targetHitgroup, snap.targetBone,
                targetPen.hits, targetPen.blocked ? 1 : 0,
                targetPen.badHitbox ? 1 : 0,
                snap.hitchanceValid ? 1 : 0, snap.hitchance,
                snap.hitchanceHits, snap.hitchanceSamples,
                snap.inaccuracy, snap.spread, snap.hitchanceMs,
                snap.aimError, snap.aimTolerance,
                snap.aimPunch[0], snap.aimPunch[1],
                snap.aimFired ? 1 : 0, snap.aimScoping ? 1 : 0,
                snap.aimScoped ? 1 : 0, snap.scopeCooldown,
                snap.aimStopping ? 1 : 0,
                (unsigned long long)(cmd ? cmd->buttons.value : 0),
                (unsigned long long)(cmd ? cmd->buttons.value_changed : 0),
                candLog);
        }

        std::lock_guard<std::mutex> lock(g_mtx);
        g_snapshot = snap;
    }

    static void OnCreateMove(void* cmd) {
        BuildSnapshot(reinterpret_cast<UsercmdLayout*>(cmd));
    }

    void Initialize() {
        CreateMoveHook::Register(&OnCreateMove);
        Log("[SemiRage] tick pipeline registered\n");
    }

    void Shutdown() {
        InterlockedExchange(&g_debug, 0);
        InterlockedExchange(&g_penCrosshair, 0);
        Rcs::SetSuppressed(false);
        ResetStopCycle();
        ResetAimCycle();
        std::lock_guard<std::mutex> lock(g_mtx);
        g_snapshot = Snapshot{};
    }

    bool IsDebug() { return g_debug != 0; }
    void SetDebug(bool enabled) {
        InterlockedExchange(&g_debug, enabled ? 1 : 0);
    }

    bool IsEnabled() { return g_enabled != 0; }
    void SetEnabled(bool enabled) {
        InterlockedExchange(&g_enabled, enabled ? 1 : 0);
        if (!enabled) Rcs::SetSuppressed(false);
    }

    bool IsAutoWall() { return g_autoWall != 0; }
    void SetAutoWall(bool enabled) {
        InterlockedExchange(&g_autoWall, enabled ? 1 : 0);
    }

    int GetShotDelay() { return (int)g_shotDelay; }
    void SetShotDelay(int ms) {
        if (ms < 0) ms = 0;
        if (ms > 500) ms = 500;
        InterlockedExchange(&g_shotDelay, ms);
    }

    int GetSmoothing() { return (int)g_smoothing; }
    void SetSmoothing(int value) {
        if (value < 0) value = 0;
        if (value > 100) value = 100;
        InterlockedExchange(&g_smoothing, value);
    }

    int GetReactionTime() { return (int)g_reactionTime; }
    void SetReactionTime(int ms) {
        if (ms < 0) ms = 0;
        if (ms > 500) ms = 500;
        InterlockedExchange(&g_reactionTime, ms);
    }

    uint32_t GetHitboxes() { return (uint32_t)g_hitboxes; }
    void SetHitboxes(uint32_t mask) {
        mask &= 0x7fu;
        if (mask == 0) mask = HB_HEAD;
        InterlockedExchange(&g_hitboxes, (LONG)mask);
    }

    bool IsAutoFire() { return g_autoFire != 0; }
    void SetAutoFire(bool enabled) { InterlockedExchange(&g_autoFire, enabled ? 1 : 0); }

    bool IsAutoScope() { return g_autoScope != 0; }
    void SetAutoScope(bool enabled) { InterlockedExchange(&g_autoScope, enabled ? 1 : 0); }

    bool IsAutoStop() { return g_autoStop != 0; }
    void SetAutoStop(bool enabled) { InterlockedExchange(&g_autoStop, enabled ? 1 : 0); }

    float GetMinDamage(int group) {
        if (group < 0 || group >= kGroupCount) return kDefaultMinDamage[kGroupCount - 1];
        return g_minDamage[group];
    }

    void SetMinDamage(int group, float value) {
        if (group < 0 || group >= kGroupCount) return;
        if (value < 0.0f) value = 0.0f;
        if (value > 200.0f) value = 200.0f;
        g_minDamage[group] = value;
    }

    float GetHitchance(int group) {
        if (group < 0 || group >= kGroupCount) return kDefaultHitchance[kGroupCount - 1];
        return g_hitchance[group];
    }

    void SetHitchance(int group, float value) {
        if (group < 0 || group >= kGroupCount) return;
        if (value < 0.0f) value = 0.0f;
        if (value > 100.0f) value = 100.0f;
        g_hitchance[group] = value;
    }

    float GetFov(int group) {
        if (group < 0 || group >= kGroupCount) return kDefaultFov[kGroupCount - 1];
        return g_fov[group];
    }

    void SetFov(int group, float value) {
        if (group < 0 || group >= kGroupCount) return;
        if (value < 0.1f) value = 0.1f;
        if (value > 180.0f) value = 180.0f;
        g_fov[group] = value;
    }

    void ResetSettings() {
        for (int i = 0; i < kGroupCount; ++i) {
            g_minDamage[i] = kDefaultMinDamage[i];
            g_hitchance[i] = kDefaultHitchance[i];
            g_fov[i] = kDefaultFov[i];
        }
        memcpy(g_penCrosshairPenetrable, kDefaultPenetrableColor, sizeof(g_penCrosshairPenetrable));
        memcpy(g_penCrosshairBlocked, kDefaultBlockedColor, sizeof(g_penCrosshairBlocked));
        g_penCrosshairOpacity = 1.0f;

        InterlockedExchange(&g_autoFire, 1);
        InterlockedExchange(&g_autoScope, 1);
        InterlockedExchange(&g_autoStop, 1);
        InterlockedExchange(&g_autoWall, 1);
        InterlockedExchange(&g_shotDelay, 0);
        InterlockedExchange(&g_hitboxes, (LONG)HB_HEAD);
        InterlockedExchange(&g_smoothing, 30);
        InterlockedExchange(&g_reactionTime, 60);
    }

    bool IsPenetrationCrosshairEnabled() { return g_penCrosshair != 0; }
    void SetPenetrationCrosshairEnabled(bool enabled) {
        InterlockedExchange(&g_penCrosshair, enabled ? 1 : 0);
    }

    float GetPenetrationCrosshairOpacity() { return g_penCrosshairOpacity; }
    void SetPenetrationCrosshairOpacity(float opacity) {
        if (opacity < 0.0f) opacity = 0.0f;
        if (opacity > 1.0f) opacity = 1.0f;
        g_penCrosshairOpacity = opacity;
    }

    float* GetPenetrationCrosshairPenetrableColor() { return g_penCrosshairPenetrable; }
    void SetPenetrationCrosshairPenetrableColor(const float color[4]) {
        if (!color) return;
        for (int i = 0; i < 4; ++i) g_penCrosshairPenetrable[i] = color[i];
    }

    float* GetPenetrationCrosshairBlockedColor() { return g_penCrosshairBlocked; }
    void SetPenetrationCrosshairBlockedColor(const float color[4]) {
        if (!color) return;
        for (int i = 0; i < 4; ++i) g_penCrosshairBlocked[i] = color[i];
    }

    bool GetSnapshot(Snapshot& out) {
        std::lock_guard<std::mutex> lock(g_mtx);
        out = g_snapshot;
        return out.valid;
    }

    static const char* HitgroupName(int hitgroup) {
        switch (hitgroup) {
        case 1: return "head";
        case 2: return "chest";
        case 3: return "stomach";
        case 4: return "left arm";
        case 5: return "right arm";
        case 6: return "left leg";
        case 7: return "right leg";
        case 8: return "neck";
        default: break;
        }
        return "unknown";
    }

    void BuildSummary(const Snapshot& s, char* out, size_t outSize) {
        if (!out || outSize == 0) return;
        out[0] = '\0';

        if (!s.valid) {
            snprintf(out, outSize, "waiting for local player");
            return;
        }

        char weapon[192];
        if (s.weaponValid) {
            snprintf(weapon, sizeof(weapon),
                "%s  [%s]  dmg %d  clip %d/%d  min %.0f  hc %.0f%%  fov %.0f",
                s.weaponName[0] ? s.weaponName : "unknown",
                WeaponData::TypeName(s.weaponType),
                s.weaponDamage, s.clip, s.maxClip, s.minDamage, s.minHitchance,
                GetFov(s.weaponGroup));
        }
        else {
            snprintf(weapon, sizeof(weapon), "no weapon resolved");
        }

        char pen[64] = {};
        if (s.weaponType >= 1 && s.weaponType <= 6) {
            if (s.penValid) {
                snprintf(pen, sizeof(pen), "autowall  %.1f  %s  %s",
                    s.penDamage, HitgroupName(s.penHitgroup),
                    s.penPenetrated ? "wallbang" : "direct");
            }
            else {
                snprintf(pen, sizeof(pen), "autowall  no hit");
            }
        }

        char crosshair[80] = {};
        if (IsPenetrationCrosshairEnabled() && s.crosshairActive) {
            if (s.crosshairClear) {
                snprintf(crosshair, sizeof(crosshair), "crosshair  clear");
            }
            else if (s.crosshairPenetrable) {
                snprintf(crosshair, sizeof(crosshair), "crosshair  penetrable  %.1f",
                    s.crosshairDamage);
            }
            else {
                snprintf(crosshair, sizeof(crosshair), "crosshair  blocked");
            }
        }

        char target[512];
        if (s.targetValid) {
            char hitchance[112] = {};
            if (s.hitchanceValid) {
                snprintf(hitchance, sizeof(hitchance),
                    "\nhitchance  %.0f%%  (%d/%d)  inacc %.4f  spread %.4f  %.2f ms",
                    s.hitchance, s.hitchanceHits, s.hitchanceSamples,
                    s.inaccuracy, s.spread, s.hitchanceMs);
            }

            char backtrack[64] = {};

            char gates[224] = {};
            if (s.combatActive) {
                snprintf(gates, sizeof(gates),
                    "\ndmg %.1f %s hg %d  gate dmg %d  hc %d%s\n"
                    "aim  err %.2f/%.2f  fire %d  scope %d  scoped %d  cd %d  stop %d",
                    s.targetDamage, s.targetPenetrated ? "pen" : "direct",
                    s.targetHitgroup,
                    s.targetDamageOk ? 1 : 0, s.targetHitchanceOk ? 1 : 0,
                    s.targetVisible ? "" : " (wall)",
                    s.aimError, s.aimTolerance,
                    s.aimFired ? 1 : 0, s.aimScoping ? 1 : 0,
                    s.aimScoped ? 1 : 0, s.scopeCooldown,
                    s.aimStopping ? 1 : 0);
            }

            snprintf(target, sizeof(target),
                "target  hp %d  %.1f m  %.1f deg\nvelocity  %.1f %.1f %.1f\ntick  %d  sim %d  visible %s%s%s%s",
                s.targetHealth, s.targetDistance, s.targetAngle,
                s.targetVelocity[0], s.targetVelocity[1], s.targetVelocity[2],
                s.tick, s.targetTick, s.targetVisible ? "yes" : "no",
                backtrack, hitchance, gates);
        }
        else {
            snprintf(target, sizeof(target), "no target (%d enemies, %d/%d pawns)",
                s.enemyCount, s.pawnCount, s.controllerCount);
        }

        if (pen[0] && crosshair[0]) {
            snprintf(out, outSize,
                "tick %d  enemies %d\n%s\npenalty %.4f  recoil %.2f\n%s\n%s\n%s",
                s.tick, s.enemyCount, weapon,
                s.accuracyPenalty, s.recoilIndex, target, pen, crosshair);
        }
        else if (pen[0]) {
            snprintf(out, outSize,
                "tick %d  enemies %d\n%s\npenalty %.4f  recoil %.2f\n%s\n%s",
                s.tick, s.enemyCount, weapon,
                s.accuracyPenalty, s.recoilIndex, target, pen);
        }
        else {
            snprintf(out, outSize,
                "tick %d  enemies %d\n%s\npenalty %.4f  recoil %.2f\n%s",
                s.tick, s.enemyCount, weapon,
                s.accuracyPenalty, s.recoilIndex, target);
        }
    }

    void RenderOverlay() {
        if (g_penCrosshair == 0) return;

        Snapshot snap;
        GetSnapshot(snap);
        if (!snap.crosshairActive) return;

        ImDrawList* dl = ImGui::GetBackgroundDrawList();
        if (!dl) return;

        const ImGuiIO& io = ImGui::GetIO();
        const float cx = io.DisplaySize.x * 0.5f;
        const float cy = io.DisplaySize.y * 0.5f;

        const float* color = snap.crosshairPenetrable
            ? g_penCrosshairPenetrable : g_penCrosshairBlocked;
        const ImU32 drawColor = ImGui::GetColorU32(
            ImVec4(color[0], color[1], color[2], color[3] * g_penCrosshairOpacity));

        constexpr float kHalf = 4.0f;

        dl->AddRectFilled(ImVec2(cx - kHalf, cy - kHalf), ImVec2(cx + kHalf, cy + kHalf),
            drawColor);
    }

    void RenderDebug() {
        if (g_debug == 0) return;

        Snapshot snap;
        GetSnapshot(snap);

        char text[1024];
        BuildSummary(snap, text, sizeof(text));

        ImGui::SetNextWindowPos(ImVec2(20.0f, 260.0f), ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowBgAlpha(0.72f);
        ImGui::Begin("Semi-rage debug", nullptr,
            ImGuiWindowFlags_NoDecoration |
            ImGuiWindowFlags_AlwaysAutoResize |
            ImGuiWindowFlags_NoSavedSettings |
            ImGuiWindowFlags_NoFocusOnAppearing |
            ImGuiWindowFlags_NoNav);
        ImGui::TextUnformatted(text);
        ImGui::End();
    }
}