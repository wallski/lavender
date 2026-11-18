#include "pch.h"
#include "SemiRage.h"
#include "../CombatShared.h"
#include "../WeaponData.h"
#include "../Spread.h"
#include "../../../../config/OffsetConfig.h"
#include "../../../hooks/CreateMoveHook.h"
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

    static float g_minDamage[kGroupCount] = {
        25.0f, 20.0f, 30.0f, 15.0f, 50.0f, 25.0f
    };
    static float g_hitchance[kGroupCount] = {
        60.0f, 60.0f, 60.0f, 40.0f, 70.0f, 60.0f
    };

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

        bool penetrated = false;
        const uintptr_t hitArray = (uintptr_t)trace.hitArrayPointer;
        const uintptr_t surfaceArray = (uintptr_t)trace.arrayPointer;

        for (int i = 0; i < numHits; ++i) {
            auto* entry = reinterpret_cast<Tracing::BulletEntry*>(
                hitArray + (uintptr_t)i * sizeof(Tracing::BulletEntry));
            if (!entry) break;

            bullet.tailLength = trace.direction.length();

            if (Tracing::HandleBulletPenetration(&trace, &bullet, entry, localTeam, nullptr)) {
                break;
            }
            if (bullet.penetrationCount <= 0 || bullet.stopped) {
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
            if (hitgroup < 1 || hitgroup > 8) continue;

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

        out.pawn = pawn;
        out.aimPoint = eye;
        out.health = health;
        out.team = (int)ReadU8(pawn + OffsetConfig::fields.m_iTeamNum);
        out.distance = (eye - localEye).Length() * kUnitToMeters;
        out.angle = CombatShared::AngleDistance(view,
            CombatShared::CalculateAngle(localEye, eye));

        return true;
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

    static void BuildSnapshot() {
        Snapshot snap{};
        snap.tick = GlobalTick();

        const uintptr_t localPawn = CombatShared::GetLocalPawn();
        if (!IsUserPtr(localPawn)) {
            std::lock_guard<std::mutex> lock(g_mtx);
            g_snapshot = snap;
            return;
        }

        snap.valid = true;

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
            std::lock_guard<std::mutex> lock(g_mtx);
            g_snapshot = snap;
            return;
        }

        const int localTeam = (int)ReadU8(localPawn + OffsetConfig::fields.m_iTeamNum);

        Candidate best{};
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
            if (!best.pawn || candidate.angle < best.angle) {
                best = candidate;
            }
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

        if (snap.weaponValid && WeaponData::IsGun(weapon)) {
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

        if (!best.pawn) {
            std::lock_guard<std::mutex> lock(g_mtx);
            g_snapshot = snap;
            return;
        }

        Vec3 head;
        if (!CombatShared::GetBonePosition(best.pawn, kHeadBone, head)) {
            head = best.aimPoint;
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
        snap.targetHead[0] = head.x;
        snap.targetHead[1] = head.y;
        snap.targetHead[2] = head.z;

        if (g_debug != 0) {
            snap.targetVisible = CombatShared::IsVisible(
                localEye, head, localPawn, best.pawn);

            if (snap.weaponValid) {
                HitchanceResult hc;
                ComputeHitchance(localEye, head, best.pawn, localPawn, weapon, hc);

                snap.hitchanceValid = hc.valid;
                snap.hitchance = hc.percent;
                snap.hitchanceHits = hc.hits;
                snap.hitchanceSamples = hc.samples;
                snap.inaccuracy = hc.inaccuracy;
                snap.spread = hc.spread;
                snap.hitchanceMs = hc.elapsedMs;
            }
        }

        std::lock_guard<std::mutex> lock(g_mtx);
        g_snapshot = snap;
    }

    static void OnCreateMove(void* cmd) {
        (void)cmd;
        BuildSnapshot();
    }

    void Initialize() {
        CreateMoveHook::Register(&OnCreateMove);
        Log("[SemiRage] tick pipeline registered\n");
    }

    void Shutdown() {
        InterlockedExchange(&g_debug, 0);
        InterlockedExchange(&g_penCrosshair, 0);
        std::lock_guard<std::mutex> lock(g_mtx);
        g_snapshot = Snapshot{};
    }

    bool IsDebug() { return g_debug != 0; }
    void SetDebug(bool enabled) {
        InterlockedExchange(&g_debug, enabled ? 1 : 0);
    }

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

    void ResetSettings() {
        for (int i = 0; i < kGroupCount; ++i) {
            g_minDamage[i] = kDefaultMinDamage[i];
            g_hitchance[i] = kDefaultHitchance[i];
        }
        memcpy(g_penCrosshairPenetrable, kDefaultPenetrableColor, sizeof(g_penCrosshairPenetrable));
        memcpy(g_penCrosshairBlocked, kDefaultBlockedColor, sizeof(g_penCrosshairBlocked));
        g_penCrosshairOpacity = 1.0f;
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

        char weapon[160];
        if (s.weaponValid) {
            snprintf(weapon, sizeof(weapon), "%s  [%s]  dmg %d  clip %d/%d  min %.0f  hc %.0f%%",
                s.weaponName[0] ? s.weaponName : "unknown",
                WeaponData::TypeName(s.weaponType),
                s.weaponDamage, s.clip, s.maxClip, s.minDamage, s.minHitchance);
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

        char target[256];
        if (s.targetValid) {
            char hitchance[112] = {};
            if (s.hitchanceValid) {
                snprintf(hitchance, sizeof(hitchance),
                    "\nhitchance  %.0f%%  (%d/%d)  inacc %.4f  spread %.4f  %.2f ms",
                    s.hitchance, s.hitchanceHits, s.hitchanceSamples,
                    s.inaccuracy, s.spread, s.hitchanceMs);
            }

            snprintf(target, sizeof(target),
                "target  hp %d  %.1f m  %.1f deg\nvelocity  %.1f %.1f %.1f\ntick  %d  sim %d  visible %s%s",
                s.targetHealth, s.targetDistance, s.targetAngle,
                s.targetVelocity[0], s.targetVelocity[1], s.targetVelocity[2],
                s.tick, s.targetTick, s.targetVisible ? "yes" : "no", hitchance);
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