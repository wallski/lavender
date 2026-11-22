#include "pch.h"
#include "Penetration.h"
#include "CombatShared.h"
#include "../../../config/OffsetConfig.h"
#include "../../../core/systems/Tracing.h"
#include "../../../core/systems/schemas/Schemas.h"
#include "../../../core/cvar/CVar.h"
#include "../../../core/diagnostics/Log.h"
#include "../../../core/diagnostics/Crash.h"
#include "../../math/hash.hpp"
#include <atomic>
#include <cmath>
#include <mutex>

namespace Penetration {

    struct BulletTraceRecord {
        float enterFraction;
        float exitFraction;
        float damageApplied;
        int   teamAtContact;
        std::uint16_t enterContactIx;
        std::uint16_t exitContactIx;
        std::uint8_t  canPenetrate;
        std::uint8_t  pad[3];
    };

    template <typename T>
    static T SafeRead(uintptr_t address, T fallback = T{}) {
        if (address < 0x10000) return fallback;
        __try { return *reinterpret_cast<T*>(address); }
        __except (EXCEPTION_EXECUTE_HANDLER) { return fallback; }
    }

    float ScaleDamage(const WeaponState::Data& weapon, int hitgroup,
        int targetArmor, bool hasHelmet, float damage, int targetTeam)
    {
        // CS2's per-team damage scale convars (1.0 in normal modes; casual and some
        // community servers change them). Reading them keeps prediction honest.
        const bool isCT = targetTeam == 3;
        const float headScale = CVar::GetFloat(isCT ? "mp_damage_scale_ct_head" : "mp_damage_scale_t_head", 1.0f);
        const float bodyScale = CVar::GetFloat(isCT ? "mp_damage_scale_ct_body" : "mp_damage_scale_t_body", 1.0f);

        switch (hitgroup) {
        case 1: damage *= weapon.headshotMultiplier * headScale; break;
        case 2:
        case 4:
        case 5:
        case 8: damage *= bodyScale; break;
        case 3: damage *= 1.25f * bodyScale; break;
        case 6:
        case 7: damage *= 0.75f * bodyScale; break;
        default: break;
        }

        const bool isHead = (hitgroup == 1);
        const bool isArmored = (hitgroup >= 1 && hitgroup <= 5) || hitgroup == 8;

        if (targetArmor <= 0 || !isArmored || (isHead && !hasHelmet)) {
            return std::floor(damage);
        }

        constexpr float armorBonus = 0.5f;
        const float ratio = weapon.armorRatio * 0.5f;

        auto toHealth = damage * ratio;
        auto toArmor = (damage - toHealth) * armorBonus;

        if (toArmor > static_cast<float>(targetArmor)) {
            toHealth = damage - (static_cast<float>(targetArmor) / armorBonus);
        }

        return std::floor(std::max(toHealth, 0.0f));
    }

    float MaxDamage(const WeaponState::Data& weapon, int hitgroup,
        int targetArmor, bool hasHelmet, int targetTeam)
    {
        if (weapon.damage <= 0.0f) return 0.0f;
        return ScaleDamage(weapon, hitgroup, targetArmor, hasHelmet, weapon.damage, targetTeam);
    }

    Result Run(const math::vector3& start, const math::vector3& end,
        const WeaponState::Data& weapon, uintptr_t targetPawn,
        uintptr_t localPawn, int localTeam, int hitgroup)
    {
        // Every caller shares the one static trace buffer below. Serializing here
        // means a render-thread caller can never interleave with the game thread
        // half-way through a trace and hand back records from the other trace.
        static std::mutex s_runMutex;
        std::lock_guard<std::mutex> guard(s_runMutex);

        Result out{};
        if (!weapon.valid || !targetPawn || weapon.damage <= 0.0f) return out;

        // Trace the whole bullet range along the aim direction (like the game does),
        // not just up to the aim point - the hit record for the target has to be in
        // the list even when the aim point sits on the far side of the hitbox.
        math::vector3 dir = end - start;
        const float dist = dir.length();
        if (dist < 1.0f) return out;
        dir = dir * (1.0f / dist);

        // TraceBullet takes a DELTA from the start, not an end position.
        const float range = weapon.range > 1.0f ? weapon.range : 8192.0f;
        const math::vector3 traceDelta = dir * range;

        const auto filter = Tracing::MakeFilter(localPawn, 0x1c300b, 3, 15);

        // Reuse one trace buffer: the autowall runs per candidate point, and this
        // struct is ~7.5 KB (a heap allocation per point was a real hitch).
        // Plain static, NOT thread_local: a dynamically initialised thread_local can
        // spin forever on first use inside a manually mapped DLL.
        static Tracing::TraceData s_trace;
        auto* trace = &s_trace;
        *trace = Tracing::TraceData{};
        trace->arrayPointer = &trace->elements;
        trace->hitArrayPointer = &trace->hitElements;

        Crash::Beat("pen:setup");
        Tracing::SetupTrace(trace, start, traceDelta, filter, 4, true);

        Crash::Beat("pen:bullet");
        Tracing::TraceBullet(trace, weapon.damage, weapon.penetration,
            weapon.rangeModifier, 4, localTeam, 0);

        Crash::Beat("pen:read");

        const int numHits = trace->numHits;

        static std::atomic<uint64_t> lastPenLog{ 0 };
        const uint64_t now = GetTickCount64();
        const bool penLog = now - lastPenLog.load(std::memory_order_relaxed) > 1000;

        if (numHits <= 0 || numHits > 64) {
            if (penLog) {
                lastPenLog.store(now, std::memory_order_relaxed);
                Log("[pen] no hits (n=%d dmg=%.0f pen=%.2f dist=%.0f)\n",
                    numHits, weapon.damage, weapon.penetration, dist);
            }
            return out;
        }

        const uintptr_t hitArray = reinterpret_cast<uintptr_t>(trace->hitArrayPointer);
        const uintptr_t surfaceArray = reinterpret_cast<uintptr_t>(trace->arrayPointer);
        if (hitArray < 0x10000 || surfaceArray < 0x10000) return out;

        int targetArmor = 0;
        bool hasHelmet = false;
        int targetTeam = 0;
        if (targetPawn >= 0x10000) {
            targetArmor = SafeRead<int>(targetPawn + SCHEMA("C_CSPlayerPawn", "m_ArmorValue"_hash));
            targetTeam = SafeRead<int>(targetPawn + SCHEMA("C_BaseEntity", "m_iTeamNum"_hash));
            if (targetArmor > 0) {
                const auto services = SafeRead<uintptr_t>(targetPawn + SCHEMA("C_BasePlayerPawn", "m_pItemServices"_hash));
                if (services >= 0x10000) {
                    hasHelmet = SafeRead<bool>(services + SCHEMA("CCSPlayer_ItemServices", "m_bHasHelmet"_hash));
                }
            }
        }

        bool penetrated = false;
        int walls = 0;
        int loggedIndex = -1;

        // Record layout, verified against the engine's per-record damage routine
        // (test byte ptr [r8+14],1  /  movzx eax,word ptr [r8+10]):
        //   0x00 enter_fraction, 0x04 exit_fraction, 0x08 damage_applied,
        //   0x0C pen_budget_left, 0x10 enter_contact_ix, 0x12 exit_contact_ix,
        //   0x14 can_penetrate, stride 0x18.
        static_assert(sizeof(BulletTraceRecord) == 0x18);
        static_assert(offsetof(BulletTraceRecord, damageApplied) == 0x08);
        static_assert(offsetof(BulletTraceRecord, enterContactIx) == 0x10);
        static_assert(offsetof(BulletTraceRecord, canPenetrate) == 0x14);

        // Damage the bullet carries into the current surface. Every record stores
        // the damage that survived the surface it belongs to, so the value on the
        // previous record is the damage the next surface receives.
        float carryDamage = weapon.damage;
        float targetDamage = 0.0f;

        for (int i = 0; i < numHits; ++i) {
            // records are POD; use guarded reads so a stale pointer cannot fault
            const auto hitAddress = hitArray + static_cast<uintptr_t>(i) * sizeof(BulletTraceRecord);
            const float damage = SafeRead<float>(hitAddress + offsetof(BulletTraceRecord, damageApplied));
            if (!std::isfinite(damage)) break;

            // The surface this record belongs to; a wall produces an entry and an
            // exit record that share the same contact index, so both resolve to it.
            const auto enterContactIx = SafeRead<std::uint16_t>(hitAddress + offsetof(BulletTraceRecord, enterContactIx));
            const auto holder = surfaceArray
                + sizeof(Tracing::TraceArrayElement) * static_cast<std::size_t>(enterContactIx & 0x7fff);
            const auto handle = SafeRead<std::uint32_t>(holder + 0x2c);

            uintptr_t entity = 0;
            if (handle && handle != 0xffffffff) entity = CombatShared::GetEntityByHandle(handle);

            // Match the target FIRST: the engine zeroes damage on whichever record
            // ends the trace, and that record is very often the target itself when
            // it is the last thing the bullet reaches.
            if (entity && entity == targetPawn) {
                out.valid = true;
                out.penetrated = penetrated;
                out.hitEntity = entity;
                out.hitgroup = hitgroup < 0 ? 1 : hitgroup;
                out.walls = walls;
                out.rawDamage = damage > 0.0f ? damage : carryDamage;
                out.distance = dist;
                out.records = numHits;
                out.damage = ScaleDamage(weapon, out.hitgroup, targetArmor, hasHelmet,
                    out.rawDamage, targetTeam);

                if (penLog) {
                    lastPenLog.store(now, std::memory_order_relaxed);
                    Log("[pen] hit i=%d raw=%.1f scaled=%.1f pen=%d walls=%d armor=%d hg=%d\n",
                        i, out.rawDamage, out.damage, penetrated ? 1 : 0, walls,
                        targetArmor, out.hitgroup);
                }
                return out;
            }

            // Trace stopped inside a surface that is not the target: nothing behind it.
            if (damage <= 0.0f) break;

            const auto canPenetrate = SafeRead<std::uint8_t>(hitAddress + offsetof(BulletTraceRecord, canPenetrate));
            if ((canPenetrate & 1) != 0) {
                penetrated = true;
                ++walls;
            }

            carryDamage = damage;
        }

        if (penLog) {
            lastPenLog.store(now, std::memory_order_relaxed);
            Log("[pen] hits=%d but no target record (pen=%d tgt=%llX)\n",
                numHits, penetrated ? 1 : 0, (unsigned long long)targetPawn);

            // Dump the raw record list so a layout regression is obvious in the log.
            for (int i = 0; i < numHits && i < 12; ++i) {
                const auto a = hitArray + static_cast<uintptr_t>(i) * sizeof(BulletTraceRecord);
                const auto dmg = SafeRead<float>(a + offsetof(BulletTraceRecord, damageApplied));
                const auto cp = SafeRead<std::uint8_t>(a + offsetof(BulletTraceRecord, canPenetrate));
                const auto ix = SafeRead<std::uint16_t>(a + offsetof(BulletTraceRecord, enterContactIx));
                const auto team = SafeRead<int>(a + offsetof(BulletTraceRecord, teamAtContact));
                const auto holderAddr = surfaceArray
                    + sizeof(Tracing::TraceArrayElement) * static_cast<std::size_t>(ix & 0x7fff);
                const auto h = SafeRead<std::uint32_t>(holderAddr + 0x2c);
                const auto ent = (!h || h == 0xffffffff) ? uintptr_t(0) : CombatShared::GetEntityByHandle(h);
                Log("  rec[%d] dmg=%.1f pen=%d ix=%d team=%d h=%X ent=%llX\n",
                    i, dmg, cp & 1, ix, team, h, (unsigned long long)ent);
            }
        }
        (void)loggedIndex;

        return out;
    }
}