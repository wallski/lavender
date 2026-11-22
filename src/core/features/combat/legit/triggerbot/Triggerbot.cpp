#include "pch.h"
#include "Triggerbot.h"
#include "UsercmdLayout.h"
#include "../../CombatShared.h"
#include "../../WeaponData.h"
#include "../../Spread.h"
#include "../rcs/Rcs.h"
#include "../../../../../core/hooks/CreateMoveHook.h"
#include "../../../../../core/memory/Proto.h"
#include "../../../../../core/diagnostics/Log.h"
#include "../../../../../config/OffsetConfig.h"
#include "../../../../../render/Renderer.h"
#include "../../../../../core/systems/Tracing.h"
#include <cmath>
#include <atomic>

namespace Triggerbot {

    static volatile LONG g_enabled = 0;
    static volatile LONG g_key = VK_XBUTTON2;
    static volatile LONG g_teamCheck = 1;
    static volatile LONG g_hitboxes = 0x01;
    static volatile LONG g_delay_ms = 60;
    static volatile LONG g_seedTrigger = 0;
    static volatile LONG g_autowall = 0;
    static volatile LONG g_minDamage = 20;

    // Level signal, not a consume-once flag. Tick() (render thread) publishes
    // where the crosshair is; the CreateMove callback (game thread) only reads
    // it. A CreateMove that races Tick() can no longer swallow a pending shot,
    // which is what made the old trigger drop shots at random.
    static std::atomic<bool>     g_onTarget{ false };
    static std::atomic<uint64_t> g_onTargetSince{ 0 };
    static std::atomic<uintptr_t> g_targetPawn{ 0 };

    static constexpr uint32_t HB_HEAD = 1u << 0;
    static constexpr uint32_t HB_NECK = 1u << 1;
    static constexpr uint32_t HB_CHEST = 1u << 2;
    static constexpr uint32_t HB_STOMACH = 1u << 3;
    static constexpr uint32_t HB_PELVIS = 1u << 4;
    static constexpr uint32_t HB_ARMS = 1u << 5;
    static constexpr uint32_t HB_LEGS = 1u << 6;

    static void ClearOnTarget() {
        g_onTarget.store(false, std::memory_order_relaxed);
        g_onTargetSince.store(0, std::memory_order_relaxed);
        g_targetPawn.store(0, std::memory_order_relaxed);
    }

    static bool ReadyToFire() {
        if (g_enabled == 0) return false;
        if (!g_onTarget.load(std::memory_order_relaxed)) return false;

        const uint64_t since = g_onTargetSince.load(std::memory_order_relaxed);
        if (since == 0) return false;

        const uint64_t now = GetTickCount64();
        if (now < since) return false;
        if (now - since < (uint64_t)g_delay_ms) return false;

        return true;
    }

    static uintptr_t ReadPtr(uintptr_t addr) {
        if (addr < 0x10000) return 0;
        __try { return *reinterpret_cast<uintptr_t*>(addr); }
        __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
    }

    static int ReadI32(uintptr_t addr) {
        if (addr < 0x10000) return 0;
        __try { return *reinterpret_cast<int*>(addr); }
        __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
    }

    static int GlobalTick() {
        const uintptr_t gv = ReadPtr(OffsetConfig::globals.dwGlobalVars);
        if (gv < 0x10000) return 0;
        return ReadI32(gv + 0x44);
    }

    static proto::base_usercmd_pb* CommandBase(UsercmdLayout* cmd) {
        if (!cmd) return nullptr;
        const uintptr_t pbRaw = reinterpret_cast<uintptr_t>(cmd->pb.base);
        if (pbRaw < 0x10000) return nullptr;
        return reinterpret_cast<proto::base_usercmd_pb*>(pbRaw + proto::message_impl_offset);
    }

    static bool ReadViewAngles(Vec3& out) {
        const uintptr_t va = OffsetConfig::globals.dwViewAngles;
        if (!va) return false;

        Vec3 a{};
        __try { a = *reinterpret_cast<Vec3*>(va); }
        __except (EXCEPTION_EXECUTE_HANDLER) { return false; }

        if (!std::isfinite(a.x) || !std::isfinite(a.y)) return false;
        out = Vec3(a.x, a.y, 0.0f);
        return true;
    }

    static bool ReadCmdAngles(UsercmdLayout* cmd, Vec3& out, bool* fromCmd = nullptr) {
        if (fromCmd) *fromCmd = false;

        proto::base_usercmd_pb* base = CommandBase(cmd);
        if (base && base->m_viewangles) {
            proto::msg_qangle* va = proto::impl_ptr<proto::msg_qangle>(base->m_viewangles);
            if (va) {
                const Vec3 a(va->x(), va->y(), 0.0f);
                if (std::isfinite(a.x) && std::isfinite(a.y)) {
                    out = a;
                    if (fromCmd) *fromCmd = true;
                    return true;
                }
            }
        }

        return ReadViewAngles(out);
    }

    static int ReadCmdClientTick(UsercmdLayout* cmd) {
        proto::base_usercmd_pb* base = CommandBase(cmd);
        if (!base) return 0;
        int t = 0;
        __try { t = base->m_client_tick; }
        __except (EXCEPTION_EXECUTE_HANDLER) { t = 0; }
        return t;
    }

    static bool TraceHitsPawn(uintptr_t localPawn, uintptr_t targetPawn,
        const Vec3& from, const Vec3& to)
    {
        auto filter = Tracing::MakeFilter(localPawn, 0x1c3003, 4);
        auto result = Tracing::Trace(
            math::vector3(from.x, from.y, from.z),
            math::vector3(to.x, to.y, to.z), filter);
        return result.hitEntity == targetPawn;
    }

    float AutowallDamage(const Vec3& start, const Vec3& end, uintptr_t localPawn,
        int localTeam, const WeaponData::Entry& weapon)
    {
        if (weapon.damage <= 0 || weapon.penetration <= 0.0f || weapon.range <= 0.0f) return 0.0f;

        Vec3 direction = end - start;
        float length = direction.Length();
        if (length < 1.0f) return 0.0f;
        if (length > weapon.range) length = weapon.range;
        direction = direction * (1.0f / length);

        const math::vector3 traceStart(start.x, start.y, start.z);
        const math::vector3 delta(direction.x * length, direction.y * length, direction.z * length);

        Tracing::Filter filter = Tracing::MakeFilter(localPawn, 0x1c300b, 3, 15);
        filter.v1[0] |= (int64_t)0x4000000000LL;
        filter.v6 |= 2;

        alignas(16) Tracing::TraceData trace{};
        Tracing::InitTraceData(&trace);
        trace.arrayPointer = &trace.elements;
        trace.hitArrayPointer = trace.hitElements;

        Tracing::SetupTrace(&trace, traceStart, delta, filter, 4, true);
        Tracing::TraceBullet(&trace, (float)weapon.damage, weapon.penetration,
            weapon.rangeModifier, 5, localTeam, 0);

        int numHits = trace.numHits;
        if (numHits <= 0) return 0.0f;

        const uintptr_t hitArray = (uintptr_t)trace.hitArrayPointer;
        const auto* last = reinterpret_cast<const Tracing::BulletEntry*>(
            hitArray + (uintptr_t)(numHits - 1) * sizeof(Tracing::BulletEntry));
        if (!last) return 0.0f;

        static ULONGLONG s_lastLog = 0;
        const ULONGLONG now = GetTickCount64();
        if (now - s_lastLog > 1000) {
            s_lastLog = now;
            Log("[aw] hits=%d lastDmg=%.1f lastEnd=%.3f lastFlags=%X len=%.0f\n",
                numHits, last->damage, last->endFraction,
                (unsigned)last->flags, length);
        }

        /* TraceBullet already ran the full penetration pass. A blocked bullet
           leaves the final entry at damage 0; otherwise its damage is the
           remaining damage after the last surface. */
        if (last->damage <= 0.0f) return 0.0f;
        return last->damage;
    }

    struct SeedDiag {
        int tick = 0;
        int clientTick = 0;
        bool fromCmd = false;
        bool anglesOk = false;
        Vec3 angles{};
        int defIndex = 0;
        int pellets = 1;
        int weaponMode = 0;
        float recoilIndex = 0.0f;
        float inaccuracy = 0.0f;
        float spread = 0.0f;
        uint32_t seed[2] = {};
        bool hit[2] = {};
        const char* reason = "none";
    };

    static void LogSeedDiag(const SeedDiag& d, bool fired) {
        static int s_lastTick = -1;
        if (d.tick == s_lastTick) return;
        s_lastTick = d.tick;

        LogFile("[seed] t=%d ct=%d src=%s ang=%d a=%.3f/%.3f def=%d pel=%d mr=%d ri=%.2f "
            "inacc=%.4f spr=%.4f s0=%u h0=%d s1=%u h1=%d fire=%d r=%s\n",
            d.tick, d.clientTick, d.fromCmd ? "cmd" : "view", d.anglesOk ? 1 : 0,
            (double)d.angles.x, (double)d.angles.y,
            d.defIndex, d.pellets, d.weaponMode, (double)d.recoilIndex,
            (double)d.inaccuracy, (double)d.spread,
            d.seed[0], d.hit[0] ? 1 : 0, d.seed[1], d.hit[1] ? 1 : 0,
            fired ? 1 : 0, d.reason);
    }

    static bool SeedShotHits(UsercmdLayout* cmd) {
        SeedDiag d{};
        bool fired = false;
        d.tick = GlobalTick();

        do {
            if (!Spread::Ready()) { d.reason = "notready"; break; }

            const uintptr_t targetPawn = g_targetPawn.load(std::memory_order_relaxed);
            if (!targetPawn) { d.reason = "notarget"; break; }

            const uintptr_t localPawn = CombatShared::GetLocalPawn();
            if (!localPawn) { d.reason = "nopawn"; break; }

            WeaponData::Entry weapon;
            if (!WeaponData::ReadActive(weapon) || !WeaponData::IsGun(weapon)) {
                d.reason = "noweapon";
                break;
            }
            if (weapon.clip == 0) { d.reason = "noclip"; break; }

            d.defIndex = weapon.defIndex;
            d.weaponMode = weapon.weaponMode;
            d.recoilIndex = weapon.recoilIndex;

            Vec3 cmdAngles;
            if (!ReadCmdAngles(cmd, cmdAngles, &d.fromCmd)) { d.reason = "noangles"; break; }
            d.anglesOk = true;
            d.angles = cmdAngles;
            d.clientTick = ReadCmdClientTick(cmd);

            const int tick = d.tick;
            if (tick <= 0) { d.reason = "notick"; break; }

            Vec3 eye;
            if (!CombatShared::GetEyePosition(localPawn, eye)) { d.reason = "noeye"; break; }

            Vec3 dirAngles = cmdAngles;
            float punchPitch = 0.0f;
            float punchYaw = 0.0f;
            if (Rcs::GetPunch(punchPitch, punchYaw)) {
                dirAngles.x += punchPitch;
                dirAngles.y += punchYaw;
            }

            Vec3 forward, right, up;
            Spread::AngleVectors(dirAngles, &forward, &right, &up);

            const float inaccuracy = Spread::GetInaccuracy(weapon.weapon);
            const float spread = Spread::GetWeaponSpread(weapon.weapon);
            const float range = weapon.range > 0.0f ? weapon.range : 8192.0f;
            d.inaccuracy = inaccuracy;
            d.spread = spread;

            int pellets = weapon.numBullets;
            if (pellets < 1) pellets = 1;
            if (pellets > 16) pellets = 16;
            d.pellets = pellets;

            bool allHit = true;
            for (int offset = 0; offset < 2; ++offset) {
                const uint32_t seed = Spread::GetSeed(cmdAngles, tick - 1 + offset);
                d.seed[offset] = seed;
                if (seed == 0) { allHit = false; d.reason = "seed0"; continue; }

                float spreadX[16] = {};
                float spreadY[16] = {};
                Spread::CalculateSpread(weapon.defIndex, pellets, weapon.weaponMode,
                    seed + 1, inaccuracy, spread, weapon.recoilIndex, spreadX, spreadY);

                bool pelletHit = false;
                for (int i = 0; i < pellets; ++i) {
                    const Vec3 direction =
                        (forward + right * spreadX[i] + up * spreadY[i]).Normalized();
                    const Vec3 end = eye + direction * range;
                    if (TraceHitsPawn(localPawn, targetPawn, eye, end)) {
                        pelletHit = true;
                        break;
                    }
                }

                d.hit[offset] = pelletHit;
                if (!pelletHit) {
                    allHit = false;
                    d.reason = (offset == 0) ? "miss0" : "miss1";
                }
            }

            if (allHit) { d.reason = "hit"; fired = true; }
        } while (0);

        LogSeedDiag(d, fired);
        return fired;
    }

    // Only ever writes the attack bit; it never clears it. The old callback
    // masked IN_ATTACK back off on the next CreateMove, which stomped the
    // player's own mouse1 and made the trigger feel like it stalled.
    static void OnCreateMoveInternal(void* cmdPtr) {
        UsercmdLayout* cmd = reinterpret_cast<UsercmdLayout*>(cmdPtr);
        if (!cmd) return;
        if (!ReadyToFire()) return;

        if (g_seedTrigger != 0) return;

        cmd->buttons.value |= 1ull;
    }

    static void OnCreateMoveLate(void* cmdPtr) {
        UsercmdLayout* cmd = reinterpret_cast<UsercmdLayout*>(cmdPtr);
        if (!cmd) return;
        if (!ReadyToFire()) return;
        if (g_seedTrigger == 0) return;

        // The seed predictor traces a clear line to the target, so it always
        // rejects wall shots. With autowall on, Tick() already required the
        // penetration damage to clear Min damage — trust that instead.
        if (g_autowall == 0 && !SeedShotHits(cmd)) return;

        cmd->buttons.value |= 1ull;
    }

    bool Initialize() {
        CreateMoveHook::Register(&OnCreateMoveInternal);
        CreateMoveHook::RegisterLate(&OnCreateMoveLate);
        return true;
    }

    void Shutdown() {
        ClearOnTarget();
    }

    bool IsEnabled() { return g_enabled != 0; }
    void SetEnabled(bool enabled) {
        InterlockedExchange(&g_enabled, enabled ? 1 : 0);
        if (!enabled) ClearOnTarget();
    }

    int GetKey() { return g_key; }
    void SetKey(int key) { InterlockedExchange(&g_key, key); }

    bool GetTeamCheck() { return g_teamCheck != 0; }
    void SetTeamCheck(bool v) { InterlockedExchange(&g_teamCheck, v ? 1 : 0); }

    uint32_t GetHitboxes() { return (uint32_t)g_hitboxes; }
    void SetHitboxes(uint32_t mask) {
        if (mask == 0) mask = HB_HEAD;
        InterlockedExchange(&g_hitboxes, (LONG)mask);
    }

    int GetDelayMs() { return g_delay_ms; }
    void SetDelayMs(int ms) {
        if (ms < 0) ms = 0;
        if (ms > 2000) ms = 2000;
        InterlockedExchange(&g_delay_ms, ms);
    }

    bool IsSeedTrigger() { return g_seedTrigger != 0; }
    void SetSeedTrigger(bool enabled) {
        InterlockedExchange(&g_seedTrigger, enabled ? 1 : 0);
    }

    bool IsAutowall() { return g_autowall != 0; }
    void SetAutowall(bool enabled) {
        InterlockedExchange(&g_autowall, enabled ? 1 : 0);
    }

    int GetMinDamage() { return (int)g_minDamage; }
    void SetMinDamage(int damage) {
        if (damage < 1) damage = 1;
        if (damage > 150) damage = 150;
        InterlockedExchange(&g_minDamage, damage);
    }

    static bool IsGameFocused() {
        HWND fg = GetForegroundWindow();
        if (!fg) return false;
        DWORD pid = 0;
        GetWindowThreadProcessId(fg, &pid);
        return pid == GetCurrentProcessId();
    }

    static int ReadLocalTeam(uintptr_t pawn) {
        int t = 0;
        __try { t = *reinterpret_cast<int*>(pawn + OffsetConfig::fields.m_iTeamNum); }
        __except (EXCEPTION_EXECUTE_HANDLER) { t = 0; }
        return t;
    }

    // Returns false only when we can positively prove the active weapon is
    // empty, so the trigger stops dry-firing into a reload.
    static bool LocalWeaponCanFire() {
        if (!OffsetConfig::fields.m_pWeaponServices
            || !OffsetConfig::fields.m_hActiveWeapon
            || !OffsetConfig::fields.m_iClip1) {
            return true; // offsets unknown -> never block
        }

        __try {
            const uintptr_t pawn = CombatShared::GetLocalPawn();
            if (!pawn) return true;

            const uintptr_t services =
                *reinterpret_cast<uintptr_t*>(pawn + OffsetConfig::fields.m_pWeaponServices);
            if (!services) return true;

            const uint32_t handle =
                *reinterpret_cast<uint32_t*>(services + OffsetConfig::fields.m_hActiveWeapon);
            if (!handle) return true;

            const uintptr_t weapon = CombatShared::GetEntityByHandle(handle);
            if (!weapon) return true;

            const int clip = *reinterpret_cast<int*>(weapon + OffsetConfig::fields.m_iClip1);
            return clip != 0;
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
            return true;
        }
    }

    static bool IsClearToBone(uintptr_t localPawn, uintptr_t targetPawn, const Vec3& bonePos,
        const WeaponData::Entry* weapon, int localTeam, float damageScale)
    {
        Vec3 eye;
        if (!CombatShared::GetEyePosition(localPawn, eye)) return false;

        const math::vector3 from{ eye.x, eye.y, eye.z };
        const math::vector3 to{ bonePos.x, bonePos.y, bonePos.z };

        auto filter = Tracing::MakeFilter(localPawn, 0x1c3003, 4);
        auto result = Tracing::Trace(from, to, filter);

        if (result.fraction >= 0.97f) return true;
        if (result.hitEntity == targetPawn) return true;
        if (!weapon) return false;

        return AutowallDamage(eye, bonePos, localPawn, localTeam, *weapon) * damageScale
            >= (float)g_minDamage;
    }

    static bool CheckBone(uintptr_t localPawn, uintptr_t targetPawn,
        const Vec3& bonePos, float cx, float cy, float radius,
        const WeaponData::Entry* weapon, int localTeam, float damageScale)
    {
        Vec3 screen;
        if (!CombatShared::WorldToScreen(bonePos, screen)) return false;

        const float dx = screen.x - cx;
        const float dy = screen.y - cy;
        if ((dx * dx + dy * dy) >= radius * radius) return false;

        return IsClearToBone(localPawn, targetPawn, bonePos, weapon, localTeam, damageScale);
    }

    static bool CheckEnemy(uintptr_t localPawn, const CombatShared::Enemy& e,
        uint32_t hb, float cx, float cy, const WeaponData::Entry* weapon, int localTeam)
    {
        constexpr float rHead = 8.0f;
        constexpr float rChest = 14.0f;
        constexpr float rStomach = 12.0f;
        constexpr float rPelvis = 12.0f;
        constexpr float rLimb = 10.0f;

        const float headScale = (weapon && weapon->headshotMultiplier > 0.0f)
            ? weapon->headshotMultiplier : 4.0f;

        if ((hb & HB_HEAD) && CheckBone(localPawn, e.pawn, e.headPos, cx, cy, rHead, weapon, localTeam, headScale)) return true;
        if ((hb & HB_NECK) && CheckBone(localPawn, e.pawn, e.neckPos, cx, cy, rHead, weapon, localTeam, 1.0f)) return true;

        if (hb & HB_CHEST) {
            if (CheckBone(localPawn, e.pawn, e.chestPos, cx, cy, rChest, weapon, localTeam, 1.0f)) return true;
            if (CheckBone(localPawn, e.pawn, e.stomachPos, cx, cy, rChest, weapon, localTeam, 1.0f)) return true;
        }

        if ((hb & HB_STOMACH) && CheckBone(localPawn, e.pawn, e.stomachPos, cx, cy, rStomach, weapon, localTeam, 1.0f)) return true;
        if ((hb & HB_PELVIS) && CheckBone(localPawn, e.pawn, e.pelvisPos, cx, cy, rPelvis, weapon, localTeam, 1.0f)) return true;

        if (hb & HB_ARMS) {
            if (CheckBone(localPawn, e.pawn, e.leftArmPos, cx, cy, rLimb, weapon, localTeam, 1.0f)) return true;
            if (CheckBone(localPawn, e.pawn, e.rightArmPos, cx, cy, rLimb, weapon, localTeam, 1.0f)) return true;
        }

        if (hb & HB_LEGS) {
            if (CheckBone(localPawn, e.pawn, e.leftLegPos, cx, cy, rLimb, weapon, localTeam, 1.0f)) return true;
            if (CheckBone(localPawn, e.pawn, e.rightLegPos, cx, cy, rLimb, weapon, localTeam, 1.0f)) return true;
        }

        return false;
    }

    void Tick() {
        if (g_enabled == 0) { ClearOnTarget(); return; }
        if (Renderer::IsMenuOpen()) { ClearOnTarget(); return; }
        if (!IsGameFocused()) { ClearOnTarget(); return; }

        if ((GetAsyncKeyState(g_key) & 0x8000) == 0) { ClearOnTarget(); return; }

        const uintptr_t localPawn = CombatShared::GetLocalPawn();
        if (!localPawn) { ClearOnTarget(); return; }

        if (!LocalWeaponCanFire()) { ClearOnTarget(); return; }

        RECT rect;
        HWND hwnd = GetForegroundWindow();
        if (!hwnd || !GetClientRect(hwnd, &rect)) { ClearOnTarget(); return; }

        const float screenW = (float)(rect.right - rect.left);
        const float screenH = (float)(rect.bottom - rect.top);
        const float cx = screenW * 0.5f;
        const float cy = screenH * 0.5f;

        const uint32_t hb = (uint32_t)g_hitboxes;
        const bool teamCheck = (g_teamCheck != 0);
        const int localTeam = ReadLocalTeam(localPawn);
        const auto& enemies = CombatShared::EnemiesFrame();

        WeaponData::Entry weapon;
        const WeaponData::Entry* autowallWeapon = nullptr;
        if (g_autowall != 0 && WeaponData::ReadActive(weapon) && WeaponData::IsGun(weapon)) {
            autowallWeapon = &weapon;
        }

        bool hasTarget = false;
        uintptr_t targetPawn = 0;
        for (const auto& e : enemies) {
            if (e.health <= 0) continue;
            if (!e.pawn) continue;
            if (teamCheck && e.team == localTeam) continue;
            if (CheckEnemy(localPawn, e, hb, cx, cy, autowallWeapon, localTeam)) {
                hasTarget = true;
                targetPawn = e.pawn;
                break;
            }
        }

        if (!hasTarget) { ClearOnTarget(); return; }

        g_targetPawn.store(targetPawn, std::memory_order_relaxed);

        // Keep the original acquisition time while we stay on target so the
        // delay is measured from when the crosshair first landed.
        if (!g_onTarget.load(std::memory_order_relaxed)
            || g_onTargetSince.load(std::memory_order_relaxed) == 0) {
            g_onTargetSince.store(GetTickCount64(), std::memory_order_relaxed);
        }
        g_onTarget.store(true, std::memory_order_relaxed);
    }
}
