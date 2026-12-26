#include "pch.h"
#include "Grenade.h"
#include "core/features/combat/CombatShared.h"
#include "core/systems/Tracing.h"
#include "core/systems/schemas/Schemas.h"
#include "core/cvar/CVar.h"
#include "config/OffsetConfig.h"
#include "../../../math/math.hpp"
#include "../../../math/hash.hpp"
#include "imgui.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace Grenade {

    static bool g_enabled = false;
    static bool g_showBounces = true;
    static bool g_showLanding = true;
    static bool g_showAura = true;
    static float g_color[4] = { 0.36f, 0.85f, 0.55f, 0.95f };
    static float g_smokeColor[4] = { 0.86f, 0.88f, 0.94f, 0.95f };
    static float g_fireColor[4] = { 1.00f, 0.47f, 0.14f, 0.95f };
    static float g_thickness = 2.0f;

    namespace {

        constexpr float kPi = 3.14159265358979323846f;

        constexpr float kTick = 1.0f / 64.0f;
        constexpr float kGravityScale = 0.4f;
        constexpr float kElasticity = 0.45f;
        constexpr float kHullSize = 2.0f;
        constexpr float kPullBack = 6.0f;
        constexpr float kForwardOffset = 22.0f;
        constexpr float kVelocityInherit = 1.25f;
        constexpr float kStopSpeedSq = 400.0f;
        constexpr float kSteepBounceNormalZ = 0.7f;
        constexpr float kSteepBounceSpeedSq = 96000.0f;
        constexpr float kPassPlayerNudge = 3.5f;

        constexpr uintptr_t kGrenadeMask = 0x2000c3001ull | 0x001c3003ull;

        constexpr float kDefaultThrowVelocity = 750.0f;
        constexpr float kMaxThrowSpeed = 750.0f;

        constexpr int kMaxTicks = 1280;
        constexpr int kTicksPerPoint = 4;
        constexpr int kMaxBounces = 20;
        constexpr int kMaxPoints = 384;

        constexpr float kSmokeRadius = 144.0f;
        constexpr float kFireRadius = 150.0f;
        constexpr float kFireCellRadius = 24.0f;
        constexpr ULONGLONG kSmokeLifetimeMs = 18000;
        constexpr ULONGLONG kInfernoScanWindowMs = 2500;
        constexpr int kMaxAuras = 24;
        constexpr int kMaxFirePoints = 64;

        constexpr ULONGLONG kSimIntervalMs = 33;

        struct SimResult {
            Vec3  points[kMaxPoints];
            float times[kMaxPoints];
            int   count = 0;
            Vec3  bounces[kMaxBounces];
            float bounceTimes[kMaxBounces];
            int   bounceCount = 0;
            Vec3  endPos{};
            float endTime = 0.0f;
            bool  valid = false;
        };

        struct Aura {
            bool      active = false;
            bool      smoke = false;
            Vec3      pos{};
            float     radius = 0.0f;
            ULONGLONG landMs = 0;
            ULONGLONG expiresMs = 0;
            uintptr_t source = 0;
            ULONGLONG lastSeen = 0;
            uintptr_t inferno = 0;
            ULONGLONG lastScan = 0;
            ULONGLONG lastRead = 0;
            int       emptyReads = 0;
            int       fireCount = 0;
            Vec3      firePoints[kMaxFirePoints];
        };

        static SimResult g_preview;
        static bool      g_previewValid = false;
        static uint32_t  g_previewDefIndex = 0;
        static uintptr_t g_previewWeapon = 0;
        static ULONGLONG g_lastPreviewMs = 0;

        struct Flight {
            bool      active = false;
            uintptr_t entity = 0;
            uint32_t  defIndex = 0;
            SimResult sim;
            Vec3      lastPos{};
            ULONGLONG startMs = 0;
            ULONGLONG lastSeen = 0;
            int       head = 0;
            int       missCount = 0;
        };

        constexpr int kMaxFlights = 4;
        static Flight g_flights[kMaxFlights];

        static bool      g_pendingThrow = false;
        static uint32_t  g_pendingDefIndex = 0;
        static ULONGLONG g_pendingMs = 0;
        static Vec3      g_pendingEndPos{};
        static uintptr_t g_thrownWeapon = 0;
        static ULONGLONG g_lastProjectileScan = 0;
        static ULONGLONG g_lastWorldScan = 0;

        static Aura g_auras[kMaxAuras];


        static float SafeReadF32(uintptr_t addr) {
            __try { return *reinterpret_cast<float*>(addr); }
            __except (EXCEPTION_EXECUTE_HANDLER) { return 0.0f; }
        }

        static uint8_t SafeReadU8(uintptr_t addr) {
            __try { return *reinterpret_cast<uint8_t*>(addr); }
            __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
        }

        static uint16_t SafeReadU16(uintptr_t addr) {
            __try { return *reinterpret_cast<uint16_t*>(addr); }
            __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
        }

        static uint32_t SafeReadU32(uintptr_t addr) {
            __try { return *reinterpret_cast<uint32_t*>(addr); }
            __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
        }

        static uintptr_t SafeReadPtr(uintptr_t addr) {
            __try { return *reinterpret_cast<uintptr_t*>(addr); }
            __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
        }

        static Vec3 SafeReadVec3(uintptr_t addr) {
            Vec3 v{};
            __try {
                v.x = *reinterpret_cast<float*>(addr + 0);
                v.y = *reinterpret_cast<float*>(addr + 4);
                v.z = *reinterpret_cast<float*>(addr + 8);
            }
            __except (EXCEPTION_EXECUTE_HANDLER) {}
            return v;
        }

        struct CvarCache {
            CConVar* ptr = nullptr;
            ULONGLONG lastRetry = 0;

            float read(const char* name, float fallback) {
                if (!this->ptr) {
                    const ULONGLONG now = GetTickCount64();
                    if ((now - this->lastRetry) > 1000) {
                        this->lastRetry = now;
                        this->ptr = CVar::Find(name);
                    }
                }
                if (!this->ptr) return fallback;
                __try { return this->ptr->m_value.f; }
                __except (EXCEPTION_EXECUTE_HANDLER) { return fallback; }
            }
        };

        static CvarCache g_svGravity{};
        static CvarCache g_molotovSlope{};

        static float Gravity() {
            const float v = g_svGravity.read("sv_gravity", 800.0f);
            if (v < 100.0f || v > 2000.0f) return 800.0f;
            return v;
        }

        static float MolotovMaxSlopeZ() {
            float degrees = g_molotovSlope.read("weapon_molotov_maxdetonateslope", 10.0f);
            if (degrees < 1.0f || degrees > 80.0f) degrees = 10.0f;
            return cosf(degrees * (kPi / 180.0f));
        }

        static uintptr_t GetActiveWeapon(uintptr_t pawn) {
            if (!OffsetConfig::fields.m_pWeaponServices ||
                !OffsetConfig::fields.m_hActiveWeapon) {
                return 0;
            }
            const uintptr_t services = SafeReadPtr(pawn + OffsetConfig::fields.m_pWeaponServices);
            if (services < 0x10000) return 0;
            const uint32_t handle = SafeReadU32(services + OffsetConfig::fields.m_hActiveWeapon);
            if (!handle) return 0;
            return CombatShared::GetEntityByHandle(handle);
        }

        static uint32_t ReadDefIndex(uintptr_t weapon) {
            const uint32_t attrMgr = SCHEMA("C_EconEntity", "m_AttributeManager"_hash);
            const uint32_t attrItem = SCHEMA("C_AttributeContainer", "m_Item"_hash);
            const uint32_t defIndex = SCHEMA("C_EconItemView", "m_iItemDefinitionIndex"_hash);
            if (!attrMgr || !attrItem || !defIndex) return 0;
            return SafeReadU16(weapon + attrMgr + attrItem + defIndex);
        }

        static float ReadThrowVelocity(uintptr_t weapon) {
            const uint32_t off = SCHEMA("CCSWeaponBaseVData", "m_flThrowVelocity"_hash);
            if (!off) return kDefaultThrowVelocity;

            const uintptr_t vdata = SafeReadPtr(weapon + OffsetConfig::fields.m_nSubclassID + 0x8);
            if (vdata < 0x10000) return kDefaultThrowVelocity;

            const float v = SafeReadF32(vdata + off);
            if (v < 100.0f || v > 3000.0f) return kDefaultThrowVelocity;
            return v;
        }

        static float ReadThrowTime(uintptr_t weapon) {
            const uint32_t off = SCHEMA("C_BaseCSGrenade", "m_fThrowTime"_hash);
            return off ? SafeReadF32(weapon + off) : 0.0f;
        }


        static bool IsGrenade(uint32_t defIndex) {
            return defIndex >= 43 && defIndex <= 48;
        }

        static bool IsSmoke(uint32_t defIndex) {
            return defIndex == 45;
        }

        static bool IsFire(uint32_t defIndex) {
            return defIndex == 46 || defIndex == 48;
        }

        static bool IsMolotov(uint32_t defIndex) {
            return IsFire(defIndex);
        }

        static bool PassesThroughEntity(uintptr_t entity) {
            if (!entity) return false;
            const char* name = CombatShared::GetSchemaName(entity);
            return name && std::strcmp(name, "C_CSPlayerPawn") == 0;
        }

        static bool ShouldDetonate(uint32_t defIndex, const Vec3& velocity, int tick) {
            const float seconds = (float)tick * kTick;

            switch (defIndex) {
            case 45:
            case 47:
            {
                const float speed2d = sqrtf(velocity.x * velocity.x + velocity.y * velocity.y);
                const float threshold = (defIndex == 47) ? 0.2f : 0.1f;
                const int checkEvery = (int)(0.2f / kTick);
                return speed2d < threshold && (tick % checkEvery) == 0;
            }

            case 46:
            case 48:
                return seconds > 2.0f;

            case 43:
            case 44:
                return (float)(tick - 8) * kTick > 1.5f;

            default:
                return false;
            }
        }

        struct GrenadeTrace {
            Vec3      end{};
            Vec3      normal{};
            uintptr_t hitEntity = 0;
            float     fraction = 1.0f;
            bool      hit = false;
        };

        static GrenadeTrace TraceSegment(uintptr_t thrower, const Vec3& from, const Vec3& to, int simTick) {
            GrenadeTrace out{};
            out.end = to;

            Vec3 cursor = from;

            for (int pass = 0; pass < 16; ++pass) {
                const Vec3 remainder = to - cursor;
                const float remainderLenSq = remainder.x * remainder.x
                    + remainder.y * remainder.y + remainder.z * remainder.z;
                if (remainderLenSq < 1.0e-8f) {
                    out.end = to;
                    return out;
                }

                const math::vector3 mins{ -kHullSize, -kHullSize, -kHullSize };
                const math::vector3 maxs{ kHullSize, kHullSize, kHullSize };
                const math::vector3 start{ cursor.x, cursor.y, cursor.z };
                const math::vector3 end{ to.x, to.y, to.z };

                const bool skipThrower = thrower && simTick < 18;
                const Tracing::Filter filter = Tracing::MakeFilter(skipThrower ? thrower : 0, kGrenadeMask, 4);
                const Tracing::Result trace = Tracing::TraceHull(start, end, mins, maxs, filter);

                if (trace.fraction >= 0.999f) {
                    out.end = to;
                    return out;
                }

                if (PassesThroughEntity(trace.hitEntity)) {
                    const float len = sqrtf(remainderLenSq);
                    const Vec3 dir{ remainder.x / len, remainder.y / len, remainder.z / len };
                    cursor = Vec3{ trace.endPos.x, trace.endPos.y, trace.endPos.z } + dir * kPassPlayerNudge;
                    continue;
                }

                out.end = Vec3{ trace.endPos.x, trace.endPos.y, trace.endPos.z };
                out.normal = Vec3{ trace.normal.x, trace.normal.y, trace.normal.z };
                out.hitEntity = trace.hitEntity;
                out.fraction = trace.fraction;
                out.hit = true;
                return out;
            }

            out.end = cursor;
            return out;
        }

        static Vec3 ClipVelocity(const Vec3& velocity, const Vec3& normal, float overbounce) {
            const float backoff = velocity.Dot(normal) * overbounce;

            Vec3 out{
                velocity.x - normal.x * backoff,
                velocity.y - normal.y * backoff,
                velocity.z - normal.z * backoff
            };

            if (fabsf(out.x) < 0.1f) out.x = 0.0f;
            if (fabsf(out.y) < 0.1f) out.y = 0.0f;
            if (fabsf(out.z) < 0.1f) out.z = 0.0f;
            return out;
        }

        static void ResolveCollision(uint32_t defIndex, const GrenadeTrace& trace,
            Vec3& position, Vec3& velocity, uintptr_t thrower, int simTick, bool& detonated) {
            detonated = false;

            if (IsMolotov(defIndex)) {
                const float speedSq = velocity.x * velocity.x +
                    velocity.y * velocity.y + velocity.z * velocity.z;
                if (trace.normal.z >= MolotovMaxSlopeZ() || speedSq < kStopSpeedSq) {
                    detonated = true;
                    velocity = Vec3{};
                    return;
                }
            }

            Vec3 newVelocity = ClipVelocity(velocity, trace.normal, 2.0f) * kElasticity;

            const float speedSq = newVelocity.x * newVelocity.x +
                newVelocity.y * newVelocity.y + newVelocity.z * newVelocity.z;

            if (trace.normal.z > kSteepBounceNormalZ) {
                if (speedSq > kSteepBounceSpeedSq) {
                    const float alignment = newVelocity.Normalized().Dot(trace.normal);
                    if (alignment > 0.5f) {
                        newVelocity = newVelocity * (1.5f - alignment);
                    }
                }

                const float afterSq = newVelocity.x * newVelocity.x +
                    newVelocity.y * newVelocity.y + newVelocity.z * newVelocity.z;
                if (afterSq < kStopSpeedSq) {
                    velocity = Vec3{};
                    return;
                }
            }

            velocity = newVelocity;

            const float remaining = 1.0f - trace.fraction;
            if (remaining > 0.0f) {
                const Vec3 next = position + velocity * (remaining * kTick);
                const GrenadeTrace post = TraceSegment(thrower, position, next, simTick);
                position = post.hit ? post.end : next;
            }
        }

        static void Simulate(uint32_t defIndex, const Vec3& start, const Vec3& initialVelocity,
            uintptr_t thrower, SimResult& out) {
            Vec3 position = start;
            Vec3 velocity = initialVelocity;
            int bounceCount = 0;
            int tickTimer = 0;
            float lastTime = 0.0f;
            bool finished = false;

            const float gravity = Gravity() * kGravityScale;

            for (int tick = 0; tick < kMaxTicks; ++tick) {
                lastTime = (float)tick * kTick;

                if (tickTimer == 0 && out.count < kMaxPoints) {
                    out.points[out.count] = position;
                    out.times[out.count] = lastTime;
                    ++out.count;
                }

                const float newVelocityZ = velocity.z - gravity * kTick;
                const Vec3 move{
                    velocity.x * kTick,
                    velocity.y * kTick,
                    (velocity.z + newVelocityZ) * 0.5f * kTick
                };
                velocity.z = newVelocityZ;

                const Vec3 intended = position + move;
                const GrenadeTrace trace = TraceSegment(thrower, position, intended, tick);

                position = trace.hit ? trace.end : intended;

                if (trace.hit) {
                    ++bounceCount;
                    if (out.bounceCount < kMaxBounces) {
                        out.bounceTimes[out.bounceCount] = lastTime;
                        out.bounces[out.bounceCount] = position;
                        ++out.bounceCount;
                    }

                    bool detonated = false;
                    ResolveCollision(defIndex, trace, position, velocity, thrower, tick, detonated);

                    if (detonated) {
                        out.endPos = position;
                        out.endTime = lastTime;
                        out.valid = out.count > 0;
                        finished = true;
                        break;
                    }
                }

                const float speedSq = velocity.x * velocity.x +
                    velocity.y * velocity.y + velocity.z * velocity.z;
                const bool stopped = fabsf(velocity.x) < 20.0f &&
                    fabsf(velocity.y) < 20.0f &&
                    speedSq < kStopSpeedSq;

                if (ShouldDetonate(defIndex, velocity, tick) || bounceCount > kMaxBounces || stopped) {
                    out.endPos = position;
                    out.endTime = lastTime;
                    out.valid = out.count > 0;
                    finished = true;
                    break;
                }

                if (trace.hit || ++tickTimer >= kTicksPerPoint) {
                    tickTimer = 0;
                }
            }

            if (!finished) {
                out.endPos = position;
                out.endTime = lastTime;
                out.valid = out.count > 1;
            }

            if (out.valid && out.count > 0 &&
                (out.points[out.count - 1] - out.endPos).Length() > 1.0f &&
                out.count < kMaxPoints) {
                out.times[out.count] = lastTime;
                out.points[out.count] = out.endPos;
                ++out.count;
            }

            if (out.endTime < 0.05f) out.endTime = 0.05f;
        }

        static void SetupThrow(bool pinPulled, float rawStrength, float throwVelocity,
            const Vec3& angles, const Vec3& eye, const Vec3& playerVelocity,
            uintptr_t thrower, Vec3& origin, Vec3& velocity) {
            float strength = 1.0f;
            if (pinPulled) {
                strength = std::clamp(rawStrength, 0.0f, 1.0f);
                if (fabsf(strength - 0.5f) <= 0.1f) strength = 0.5f;
            }

            float pitch = angles.x;
            if (pitch > 90.0f) pitch -= 360.0f;
            else if (pitch < -90.0f) pitch += 360.0f;
            pitch -= (90.0f - fabsf(pitch)) * 10.0f / 90.0f;

            const float pitchRad = pitch * (kPi / 180.0f);
            const float yawRad = angles.y * (kPi / 180.0f);
            const Vec3 forward{
                cosf(pitchRad) * cosf(yawRad),
                cosf(pitchRad) * sinf(yawRad),
                -sinf(pitchRad)
            };

            Vec3 eyePos = eye;
            eyePos.z += strength * 12.0f - 12.0f;

            const Vec3 probeEnd = eyePos + forward * kForwardOffset;
            const GrenadeTrace probe = TraceSegment(thrower, eyePos, probeEnd, 0);
            origin = probe.end - forward * kPullBack;

            const float baseVel = std::clamp(throwVelocity * 0.9f, 15.0f, kMaxThrowSpeed);
            const float throwSpeed = (strength * 0.7f + 0.3f) * baseVel;
            velocity = forward * throwSpeed + playerVelocity * kVelocityInherit;
        }

        static void BuildPreview(uintptr_t pawn, uintptr_t weapon, uint32_t defIndex) {
            const uint32_t pinOff = SCHEMA("C_BaseCSGrenade", "m_bPinPulled"_hash);
            const uint32_t strengthOff = SCHEMA("C_BaseCSGrenade", "m_flThrowStrength"_hash);

            const bool pinPulled = pinOff ? (SafeReadU8(weapon + pinOff) != 0) : false;
            const float strength = strengthOff ? SafeReadF32(weapon + strengthOff) : 1.0f;
            const float throwVelocity = ReadThrowVelocity(weapon);

            Vec3 eye{};
            if (!CombatShared::GetEyePosition(pawn, eye)) return;

            const Vec3 angles = OffsetConfig::globals.dwViewAngles
                ? SafeReadVec3(OffsetConfig::globals.dwViewAngles)
                : Vec3{};
            const Vec3 playerVelocity = OffsetConfig::fields.m_vecAbsVelocity
                ? SafeReadVec3(pawn + OffsetConfig::fields.m_vecAbsVelocity)
                : Vec3{};

            Vec3 origin{}, velocity{};
            SetupThrow(pinPulled, strength, throwVelocity, angles, eye, playerVelocity,
                pawn, origin, velocity);

            g_preview = SimResult{};
            Simulate(defIndex, origin, velocity, pawn, g_preview);

            g_previewDefIndex = defIndex;
            g_previewWeapon = weapon;
            g_previewValid = g_preview.valid && g_preview.count >= 2;
            g_lastPreviewMs = GetTickCount64();
        }

        static Aura* AllocAuraSlot() {
            for (int i = 0; i < kMaxAuras; ++i) {
                if (!g_auras[i].active) return &g_auras[i];
            }

            int slot = -1;
            ULONGLONG oldest = ~0ull;
            for (int i = 0; i < kMaxAuras; ++i) {
                if (g_auras[i].landMs < oldest) { oldest = g_auras[i].landMs; slot = i; }
            }
            return slot >= 0 ? &g_auras[slot] : nullptr;
        }

        static Aura* FindLinkedAura(uintptr_t source) {
            for (Aura& aura : g_auras) {
                if (aura.active && aura.source == source) return &aura;
            }
            return nullptr;
        }

        static void UpsertLinkedAura(uintptr_t source, bool smoke, const Vec3& pos,
            uintptr_t inferno, ULONGLONG now) {
            Aura* aura = FindLinkedAura(source);

            if (!aura) {
                for (Aura& existing : g_auras) {
                    if (!existing.active || existing.source != 0) continue;
                    if (existing.smoke != smoke) continue;
                    if ((existing.pos - pos).Length() >= 150.0f) continue;

                    aura = &existing;
                    break;
                }
            }

            if (!aura) {
                aura = AllocAuraSlot();
                if (!aura) return;

                *aura = Aura{};
                aura->active = true;
                aura->smoke = smoke;
                aura->radius = smoke ? kSmokeRadius : kFireRadius;
                aura->landMs = now;
            }

            aura->source = source;
            aura->lastSeen = now;
            aura->pos = pos;
            if (inferno) aura->inferno = inferno;
        }

        static void DeployAuraAt(const Vec3& pos, uint32_t defIndex, ULONGLONG landMs) {
            if (!IsSmoke(defIndex) && !IsFire(defIndex)) return;

            const bool smoke = IsSmoke(defIndex);
            const ULONGLONG lifetimeMs = smoke ? kSmokeLifetimeMs : 20000;

            for (Aura& existing : g_auras) {
                if (!existing.active || existing.smoke != smoke) continue;
                if ((existing.pos - pos).Length() >= 150.0f) continue;

                existing.pos = pos;
                existing.landMs = landMs;
                existing.expiresMs = landMs + lifetimeMs;
                return;
            }

            int slot = -1;
            for (int i = 0; i < kMaxAuras; ++i) {
                if (!g_auras[i].active) { slot = i; break; }
            }
            if (slot < 0) {
                ULONGLONG oldest = ~0ull;
                for (int i = 0; i < kMaxAuras; ++i) {
                    if (g_auras[i].landMs < oldest) { oldest = g_auras[i].landMs; slot = i; }
                }
            }
            if (slot < 0) return;

            Aura& aura = g_auras[slot];
            aura = Aura{};
            aura.active = true;
            aura.smoke = smoke;
            aura.pos = pos;
            aura.radius = smoke ? kSmokeRadius : kFireRadius;
            aura.landMs = landMs;
            aura.expiresMs = landMs + lifetimeMs;
        }

        static uintptr_t GetAbsOriginPtr(uintptr_t entity, Vec3& out) {
            if (!OffsetConfig::fields.m_pGameSceneNode || !OffsetConfig::fields.m_vecAbsOrigin) return 0;
            const uintptr_t sceneNode = SafeReadPtr(entity + OffsetConfig::fields.m_pGameSceneNode);
            if (sceneNode < 0x10000) return 0;
            out = SafeReadVec3(sceneNode + OffsetConfig::fields.m_vecAbsOrigin);
            return sceneNode;
        }

        static void ScanWorldSmokes(ULONGLONG now) {
            const uint32_t smokeBeginOff = SCHEMA("C_SmokeGrenadeProjectile", "m_nSmokeEffectTickBegin"_hash);
            const uint32_t fireCountOff = SCHEMA("C_Inferno", "m_fireCount"_hash);
            constexpr int kMaxScan = 2048;

            for (int i = 1; i < kMaxScan; ++i) {
                const uintptr_t entity = CombatShared::GetEntityByIndex(i);
                if (!entity) continue;

                const char* name = CombatShared::GetSchemaName(entity);
                if (!name) continue;

                if (std::strcmp(name, "C_SmokeGrenadeProjectile") == 0) {
                    if (!smokeBeginOff || SafeReadU32(entity + smokeBeginOff) == 0) continue;

                    Vec3 pos{};
                    if (!GetAbsOriginPtr(entity, pos)) continue;

                    UpsertLinkedAura(entity, true, pos, 0, now);
                }
                else if (std::strcmp(name, "C_Inferno") == 0) {
                    const int fireCount = fireCountOff
                        ? (int)SafeReadU32(entity + fireCountOff) : 0;
                    if (fireCount <= 0 || fireCount > kMaxFirePoints) continue;

                    Vec3 pos{};
                    if (!GetAbsOriginPtr(entity, pos)) continue;

                    UpsertLinkedAura(entity, false, pos, entity, now);
                }
            }
        }


        static uint32_t DefIndexForProjectile(const char* name) {
            if (!name) return 0;
            if (std::strcmp(name, "C_SmokeGrenadeProjectile") == 0) return 45;
            if (std::strcmp(name, "C_MolotovProjectile") == 0)       return 46;
            if (std::strcmp(name, "C_HEGrenadeProjectile") == 0)     return 44;
            if (std::strcmp(name, "C_FlashbangProjectile") == 0)     return 43;
            if (std::strcmp(name, "C_DecoyProjectile") == 0)         return 47;
            return 0;
        }

        static bool IsTracked(uintptr_t entity) {
            for (const Flight& flight : g_flights) {
                if (flight.active && flight.entity == entity) return true;
            }
            return false;
        }

        static Flight* FreeFlight() {
            for (Flight& flight : g_flights) {
                if (!flight.active) return &flight;
            }
            return nullptr;
        }

        static void EndFlight(Flight& flight) {
            if (flight.active && (IsSmoke(flight.defIndex) || IsFire(flight.defIndex))) {
                DeployAuraAt(flight.lastPos, flight.defIndex, GetTickCount64());
            }
            flight = Flight{};
        }

        static void ScanProjectiles(uintptr_t localPawn) {
            const uint32_t initialPosOff = SCHEMA("C_BaseCSGrenadeProjectile", "m_vInitialPosition"_hash);
            const uint32_t initialVelOff = SCHEMA("C_BaseCSGrenadeProjectile", "m_vInitialVelocity"_hash);
            const uint32_t throwerOff = SCHEMA("C_BaseGrenade", "m_hThrower"_hash);
            if (!initialPosOff || !initialVelOff || !throwerOff) return;

            constexpr int kMaxScan = 2048;

            uint32_t localPawnHandle = 0;
            {
                const uintptr_t controller = CombatShared::GetLocalController();
                if (controller && OffsetConfig::fields.m_hPlayerPawn) {
                    localPawnHandle = SafeReadU32(controller + OffsetConfig::fields.m_hPlayerPawn);
                }
            }

            for (int i = 1; i < kMaxScan; ++i) {
                const uintptr_t entity = CombatShared::GetEntityByIndex(i);
                if (!entity || IsTracked(entity)) continue;

                const uint32_t defIndex = DefIndexForProjectile(CombatShared::GetSchemaName(entity));
                if (!defIndex) continue;

                const uint32_t throwerHandle = SafeReadU32(entity + throwerOff);
                const uintptr_t thrower = throwerHandle ? CombatShared::GetEntityByHandle(throwerHandle) : 0;
                const bool ours = (thrower && thrower == localPawn)
                    || (localPawnHandle && throwerHandle == localPawnHandle);
                if (!ours) continue;

                const Vec3 initialPos = SafeReadVec3(entity + initialPosOff);
                const Vec3 initialVel = SafeReadVec3(entity + initialVelOff);
                if (initialVel.Length() < 1.0f) continue;

                Flight* flight = FreeFlight();
                if (!flight) return;

                const ULONGLONG now = GetTickCount64();
                flight->active = true;
                flight->entity = entity;
                flight->defIndex = defIndex;
                flight->lastPos = initialPos;
                flight->startMs = now;
                flight->lastSeen = now;
                flight->head = 0;
                flight->missCount = 0;

                Simulate(defIndex, initialPos, initialVel, localPawn, flight->sim);
            }
        }

        static void UpdateFlights(ULONGLONG now) {
            const uint32_t smokeBeginOff = SCHEMA("C_SmokeGrenadeProjectile", "m_nSmokeEffectTickBegin"_hash);
            const uint32_t explodeBeginOff = SCHEMA("C_BaseCSGrenadeProjectile", "m_nExplodeEffectTickBegin"_hash);
            const uint32_t decoyTickOff = SCHEMA("C_DecoyProjectile", "m_nDecoyShotTick"_hash);

            for (Flight& flight : g_flights) {
                if (!flight.active) continue;

                Vec3 pos{};
                if (!GetAbsOriginPtr(flight.entity, pos)) {
                    if (++flight.missCount >= 3) EndFlight(flight);
                    continue;
                }

                flight.missCount = 0;
                flight.lastPos = pos;
                flight.lastSeen = now;

                bool detonated = false;
                if (IsSmoke(flight.defIndex)) {
                    detonated = smokeBeginOff && SafeReadU32(flight.entity + smokeBeginOff) != 0;
                }
                else if (flight.defIndex == 43 || flight.defIndex == 44) {
                    detonated = explodeBeginOff && SafeReadU32(flight.entity + explodeBeginOff) != 0;
                }
                else if (flight.defIndex == 47) {
                    detonated = decoyTickOff && SafeReadU32(flight.entity + decoyTickOff) != 0;
                }

                const float elapsed = (float)((now - flight.startMs) * 0.001);
                const bool expired = elapsed > flight.sim.endTime + 2.0f && elapsed > 1.0f;

                if (detonated || expired || elapsed > 20.0f) {
                    EndFlight(flight);
                }
            }
        }

        static void FlightHead(const Flight& flight, int& headIndex, Vec3& headPos) {
            headIndex = flight.head;
            headPos = flight.lastPos;

            if (flight.sim.count < 2) return;

            int best = flight.head;
            float bestDist = (flight.sim.points[flight.head] - flight.lastPos).Length();

            for (int i = flight.head + 1; i < flight.sim.count; ++i) {
                const float dist = (flight.sim.points[i] - flight.lastPos).Length();
                if (dist < bestDist) {
                    bestDist = dist;
                    best = i;
                }
            }

            headIndex = best;
        }

        static uintptr_t FindInferno(const Vec3& nearPos) {
            constexpr int kMaxScan = 2048;
            constexpr float kMaxDistSq = 500.0f * 500.0f;

            for (int i = 1; i < kMaxScan; ++i) {
                const uintptr_t entity = CombatShared::GetEntityByIndex(i);
                if (!entity) continue;

                const char* name = CombatShared::GetSchemaName(entity);
                if (!name || std::strcmp(name, "C_Inferno") != 0) continue;

                Vec3 origin{};
                if (!GetAbsOriginPtr(entity, origin)) continue;

                const float dx = origin.x - nearPos.x;
                const float dy = origin.y - nearPos.y;
                const float dz = origin.z - nearPos.z;
                if (dx * dx + dy * dy + dz * dz < kMaxDistSq) return entity;
            }

            return 0;
        }

        static void RefreshFireCells(Aura& aura, ULONGLONG now) {
            if ((now - aura.lastRead) < 100) return;
            aura.lastRead = now;

            const uint32_t positionsOff = SCHEMA("C_Inferno", "m_firePositions"_hash);
            const uint32_t burningOff = SCHEMA("C_Inferno", "m_bFireIsBurning"_hash);
            const uint32_t countOff = SCHEMA("C_Inferno", "m_fireCount"_hash);
            if (!positionsOff || !burningOff || !countOff) {
                aura.active = false;
                return;
            }

            int count = 0;
            __try {
                count = *reinterpret_cast<int*>(aura.inferno + countOff);
            }
            __except (EXCEPTION_EXECUTE_HANDLER) {
                aura.active = false;
                return;
            }

            if (count <= 0 || count > kMaxFirePoints) {
                if (++aura.emptyReads >= 4) aura.active = false;
                return;
            }

            aura.emptyReads = 0;
            aura.fireCount = 0;

            for (int cell = 0; cell < count; ++cell) {
                bool burning = false;
                __try {
                    burning = *reinterpret_cast<uint8_t*>(aura.inferno + burningOff + (uint32_t)cell) != 0;
                }
                __except (EXCEPTION_EXECUTE_HANDLER) {
                    aura.active = false;
                    return;
                }

                if (!burning) continue;

                aura.firePoints[aura.fireCount++] =
                    SafeReadVec3(aura.inferno + positionsOff + (uint32_t)cell * 12);
            }
        }

        static void UpdateAuras() {
            const ULONGLONG now = GetTickCount64();

            for (Aura& aura : g_auras) {
                if (!aura.active) continue;

                if (aura.source) {
                    if (now - aura.lastSeen > 900) {
                        aura.active = false;
                        continue;
                    }
                }
                else if (now >= aura.expiresMs) {
                    aura.active = false;
                    continue;
                }

                if (now < aura.landMs) continue;

                if (aura.smoke) continue;

                if (aura.inferno == 0) {
                    if (now - aura.landMs > kInfernoScanWindowMs) {
                        aura.active = false;
                        continue;
                    }
                    if ((now - aura.lastScan) >= 150) {
                        aura.lastScan = now;
                        aura.inferno = FindInferno(aura.pos);
                    }
                    continue;
                }

                RefreshFireCells(aura, now);
            }
        }


        static ImU32 ColU32(const float c[4], float alphaScale) {
            int a = (int)(c[3] * 255.0f * alphaScale);
            if (a < 0) a = 0;
            if (a > 255) a = 255;
            return IM_COL32((int)(c[0] * 255.0f), (int)(c[1] * 255.0f),
                (int)(c[2] * 255.0f), a);
        }

        static float g_limitX = 0.0f;
        static float g_limitY = 0.0f;

        static bool Project(const Vec3& world, ImVec2& screen) {
            Vec3 out{};
            if (!CombatShared::WorldToScreen(world, out)) return false;
            if (out.x < -g_limitX || out.x > g_limitX ||
                out.y < -g_limitY || out.y > g_limitY) {
                return false;
            }
            screen = ImVec2(out.x, out.y);
            return true;
        }

        static void DrawGroundAura(ImDrawList* drawList, const Vec3& center, float radius,
            const float color[4]) {
            constexpr int kSegments = 48;

            ImVec2 points[kSegments];
            bool onScreen[kSegments] = {};
            int visible = 0;

            for (int i = 0; i < kSegments; ++i) {
                const float angle = (float)i / (float)kSegments * 2.0f * kPi;
                const Vec3 world{
                    center.x + cosf(angle) * radius,
                    center.y + sinf(angle) * radius,
                    center.z
                };

                ImVec2 screen{};
                if (!Project(world, screen)) continue;

                points[i] = screen;
                onScreen[i] = true;
                ++visible;
            }

            if (visible == 0) return;

            if (visible == kSegments) {
                drawList->AddConvexPolyFilled(points, kSegments, ColU32(color, 0.13f));
            }

            const ImU32 outline = ColU32(color, 0.85f);
            for (int i = 0; i < kSegments; ++i) {
                const int j = (i + 1) % kSegments;
                if (onScreen[i] && onScreen[j]) {
                    drawList->AddLine(points[i], points[j], outline, 1.5f);
                }
            }
        }

        static float Cross2D(const ImVec2& o, const ImVec2& a, const ImVec2& b) {
            return (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x);
        }

        static int BuildHull(ImVec2* pts, int count, ImVec2* hull) {
            if (count < 3) return 0;

            std::sort(pts, pts + count, [](const ImVec2& a, const ImVec2& b) {
                if (a.x != b.x) return a.x < b.x;
                return a.y < b.y;
            });

            int k = 0;
            for (int i = 0; i < count; ++i) {
                while (k >= 2 && Cross2D(hull[k - 2], hull[k - 1], pts[i]) <= 0.0f) k--;
                hull[k++] = pts[i];
            }
            for (int i = count - 2, t = k + 1; i >= 0; --i) {
                while (k >= t && Cross2D(hull[k - 2], hull[k - 1], pts[i]) <= 0.0f) k--;
                hull[k++] = pts[i];
            }
            if (k > 1) k--;

            float area2 = 0.0f;
            for (int i = 0; i < k; ++i) {
                const ImVec2& a = hull[i];
                const ImVec2& b = hull[(i + 1) % k];
                area2 += a.x * b.y - b.x * a.y;
            }
            if (area2 < 0.0f) std::reverse(hull, hull + k);

            return k;
        }

        static void DrawFireCells(ImDrawList* drawList, const Aura& aura, const float color[4]) {
            if (aura.fireCount <= 0) return;

            constexpr int kSegments = 12;
            constexpr int kMaxPts = kMaxFirePoints * kSegments;
            static ImVec2 points[kMaxPts];
            static ImVec2 hull[kMaxPts];

            int count = 0;
            const float radius = kFireCellRadius;

            for (int cell = 0; cell < aura.fireCount; ++cell) {
                const Vec3& center = aura.firePoints[cell];

                for (int i = 0; i < kSegments; ++i) {
                    const float angle = (float)i / (float)kSegments * 2.0f * kPi;
                    const Vec3 world{
                        center.x + cosf(angle) * radius,
                        center.y + sinf(angle) * radius,
                        center.z
                    };

                    ImVec2 screen{};
                    if (!Project(world, screen)) continue;
                    if (count < kMaxPts) points[count++] = screen;
                }
            }

            if (count < 3) return;

            const int hn = BuildHull(points, count, hull);
            if (hn < 3) return;

            drawList->AddConvexPolyFilled(hull, hn, ColU32(color, 0.16f));

            const ImU32 outline = ColU32(color, 0.85f);
            for (int i = 0; i < hn; ++i) {
                drawList->AddLine(hull[i], hull[(i + 1) % hn], outline, 1.5f);
            }
        }

        static void DrawAura(ImDrawList* drawList, const Aura& aura) {
            if (aura.smoke) {
                DrawGroundAura(drawList, aura.pos, kSmokeRadius, g_smokeColor);
                return;
            }

            if (aura.fireCount > 0) {
                DrawFireCells(drawList, aura, g_fireColor);
            }
            else {
                DrawGroundAura(drawList, aura.pos, kFireRadius, g_fireColor);
            }
        }

        static void DrawTrail(ImDrawList* drawList, const SimResult& sim, bool eaten,
            int headIndex, const Vec3& headPos) {
            const int total = sim.count;
            if (total < 2) return;

            const int first = eaten ? headIndex : 0;

            if (first < total) {
                if (first > 0) {
                    ImVec2 from{}, to{};
                    if (Project(headPos, from) && Project(sim.points[first], to)) {
                        float t = (float)first / (float)(total - 1);
                        drawList->AddLine(from, to, ColU32(g_color, 1.0f - t * 0.55f), g_thickness);
                    }
                }

                for (int i = first; i + 1 < total; ++i) {
                    ImVec2 from{}, to{};
                    if (!Project(sim.points[i], from)) continue;
                    if (!Project(sim.points[i + 1], to)) continue;

                    const float t = (float)i / (float)(total - 1);
                    drawList->AddLine(from, to, ColU32(g_color, 1.0f - t * 0.55f), g_thickness);
                }
            }

            const ImU32 marker = ColU32(g_color, 1.0f);

            if (g_showBounces) {
                for (int i = 0; i < sim.bounceCount; ++i) {
                    if (eaten && sim.bounceTimes[i] <= sim.times[first < total ? first : total - 1]) continue;

                    ImVec2 screen{};
                    if (!Project(sim.bounces[i], screen)) continue;
                    drawList->AddRectFilled(ImVec2(screen.x - 3.0f, screen.y - 3.0f),
                        ImVec2(screen.x + 3.0f, screen.y + 3.0f),
                        IM_COL32(0, 0, 0, 190));
                    drawList->AddRectFilled(ImVec2(screen.x - 2.0f, screen.y - 2.0f),
                        ImVec2(screen.x + 2.0f, screen.y + 2.0f), marker);
                }
            }

            if (g_showLanding) {
                ImVec2 screen{};
                if (Project(sim.endPos, screen)) {
                    drawList->AddRectFilled(ImVec2(screen.x - 5.0f, screen.y - 5.0f),
                        ImVec2(screen.x + 5.0f, screen.y + 5.0f),
                        IM_COL32(0, 0, 0, 200));
                    drawList->AddRectFilled(ImVec2(screen.x - 4.0f, screen.y - 4.0f),
                        ImVec2(screen.x + 4.0f, screen.y + 4.0f), marker);
                }
            }
        }

        }


    bool IsEnabled() { return g_enabled; }
    void SetEnabled(bool enabled) { g_enabled = enabled; }

    bool IsShowBounces() { return g_showBounces; }
    void SetShowBounces(bool enabled) { g_showBounces = enabled; }

    bool IsShowLanding() { return g_showLanding; }
    void SetShowLanding(bool enabled) { g_showLanding = enabled; }

    bool IsShowAura() { return g_showAura; }
    void SetShowAura(bool enabled) { g_showAura = enabled; }

    float* GetColor() { return g_color; }
    void SetColor(const float color[4]) {
        if (!color) return;
        for (int i = 0; i < 4; ++i) g_color[i] = color[i];
    }

    float* GetSmokeColor() { return g_smokeColor; }
    void SetSmokeColor(const float color[4]) {
        if (!color) return;
        for (int i = 0; i < 4; ++i) g_smokeColor[i] = color[i];
    }

    float* GetFireColor() { return g_fireColor; }
    void SetFireColor(const float color[4]) {
        if (!color) return;
        for (int i = 0; i < 4; ++i) g_fireColor[i] = color[i];
    }

    float GetThickness() { return g_thickness; }
    void SetThickness(float thickness) { g_thickness = std::clamp(thickness, 1.0f, 5.0f); }

    void Shutdown() {
        g_previewValid = false;
        g_previewWeapon = 0;
        g_previewDefIndex = 0;
        g_pendingThrow = false;
        g_pendingDefIndex = 0;
        g_pendingMs = 0;
        g_thrownWeapon = 0;
        g_lastProjectileScan = 0;
        g_lastWorldScan = 0;
        for (Flight& flight : g_flights) flight = Flight{};
        for (Aura& aura : g_auras) aura = Aura{};
    }

    void Render() {
        if (!g_enabled) {
            g_previewValid = false;
            g_pendingThrow = false;
            g_thrownWeapon = 0;
            for (Flight& flight : g_flights) flight = Flight{};
            for (Aura& aura : g_auras) aura = Aura{};
            return;
        }

        const uintptr_t pawn = CombatShared::GetLocalPawn();
        if (!pawn) {
            g_previewValid = false;
            g_thrownWeapon = 0;
            return;
        }

        const uintptr_t weapon = GetActiveWeapon(pawn);
        const uint32_t defIndex = weapon ? ReadDefIndex(weapon) : 0;
        const ULONGLONG now = GetTickCount64();

        if (g_thrownWeapon && weapon != g_thrownWeapon) {
            g_thrownWeapon = 0;
        }

        if (weapon && IsGrenade(defIndex) && ReadThrowTime(weapon) <= 0.0f) {
            if (weapon == g_thrownWeapon) {
                if ((now - g_pendingMs) >= 1000) g_thrownWeapon = 0;
                g_previewValid = false;
                g_previewWeapon = 0;
            }
            else {
                g_pendingThrow = false;

                if (!g_previewValid || g_previewDefIndex != defIndex ||
                    g_previewWeapon != weapon || (now - g_lastPreviewMs) >= kSimIntervalMs) {
                    BuildPreview(pawn, weapon, defIndex);
                }
            }
        }
        else if (g_previewValid) {
            const bool thrown = g_previewWeapon && ReadThrowTime(g_previewWeapon) > 0.0f;

            if (thrown) {
                g_thrownWeapon = g_previewWeapon;
                g_pendingThrow = true;
                g_pendingDefIndex = g_previewDefIndex;
                g_pendingMs = now;
                g_pendingEndPos = g_preview.endPos;
            }

            g_previewValid = false;
            g_previewWeapon = 0;
        }

        const bool pendingAlive = g_pendingThrow && (now - g_pendingMs) < 750;
        if (pendingAlive && (now - g_lastProjectileScan) >= 50) {
            g_lastProjectileScan = now;
            ScanProjectiles(pawn);
        }
        else if (!g_pendingThrow && (now - g_lastProjectileScan) >= 500) {
            g_lastProjectileScan = now;
            ScanProjectiles(pawn);
        }

        if (g_pendingThrow) {
            bool tracked = false;
            for (const Flight& flight : g_flights) {
                if (flight.active && flight.defIndex == g_pendingDefIndex) { tracked = true; break; }
            }

            if (tracked) {
                g_pendingThrow = false;
            }
            else if ((now - g_pendingMs) >= 750) {
                DeployAuraAt(g_pendingEndPos, g_pendingDefIndex, now);
                g_pendingThrow = false;
            }
        }

        if (g_showAura && (now - g_lastWorldScan) >= 250) {
            g_lastWorldScan = now;
            ScanWorldSmokes(now);
        }

        UpdateFlights(now);
        UpdateAuras();

        ImDrawList* drawList = ImGui::GetBackgroundDrawList();
        if (!drawList) return;

        const ImVec2 display = ImGui::GetIO().DisplaySize;
        if (display.x <= 0.0f || display.y <= 0.0f) return;

        g_limitX = display.x * 2.0f;
        g_limitY = display.y * 2.0f;

        if (g_showAura) {
            for (const Aura& aura : g_auras) {
                if (aura.active) DrawAura(drawList, aura);
            }
        }

        if (g_showAura && g_previewValid) {
            if (IsSmoke(g_previewDefIndex)) {
                DrawGroundAura(drawList, g_preview.endPos, kSmokeRadius, g_smokeColor);
            }
            else if (IsFire(g_previewDefIndex)) {
                DrawGroundAura(drawList, g_preview.endPos, kFireRadius, g_fireColor);
            }
        }

        if (g_previewValid) {
            DrawTrail(drawList, g_preview, false, 0, Vec3{});
        }

        for (Flight& flight : g_flights) {
            if (!flight.active) continue;
            if (flight.sim.count < 2) continue;

            int headIndex = 0;
            Vec3 headPos{};
            FlightHead(flight, headIndex, headPos);
            if (headIndex > flight.head) flight.head = headIndex;

            DrawTrail(drawList, flight.sim, true, flight.head, headPos);

            if (g_showAura) {
                if (IsSmoke(flight.defIndex)) {
                    DrawGroundAura(drawList, flight.sim.endPos, kSmokeRadius, g_smokeColor);
                }
                else if (IsFire(flight.defIndex)) {
                    DrawGroundAura(drawList, flight.sim.endPos, kFireRadius, g_fireColor);
                }
            }
        }
    }

}