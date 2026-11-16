#include "pch.h"
#include "Triggerbot.h"
#include "UsercmdLayout.h"
#include "../../CombatShared.h"
#include "../../../../../core/hooks/CreateMoveHook.h"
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

    // Level signal, not a consume-once flag. Tick() (render thread) publishes
    // where the crosshair is; the CreateMove callback (game thread) only reads
    // it. A CreateMove that races Tick() can no longer swallow a pending shot,
    // which is what made the old trigger drop shots at random.
    static std::atomic<bool>     g_onTarget{ false };
    static std::atomic<uint64_t> g_onTargetSince{ 0 };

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
    }

    // Only ever writes the attack bit; it never clears it. The old callback
    // masked IN_ATTACK back off on the next CreateMove, which stomped the
    // player's own mouse1 and made the trigger feel like it stalled.
    static void OnCreateMoveInternal(void* cmdPtr) {
        UsercmdLayout* cmd = reinterpret_cast<UsercmdLayout*>(cmdPtr);
        if (!cmd) return;
        if (g_enabled == 0) return;
        if (!g_onTarget.load(std::memory_order_relaxed)) return;

        const uint64_t since = g_onTargetSince.load(std::memory_order_relaxed);
        if (since == 0) return;

        const uint64_t now = GetTickCount64();
        if (now < since) return;
        if (now - since < (uint64_t)g_delay_ms) return;

        cmd->buttons.value |= 1ull;
    }

    bool Initialize() {
        CreateMoveHook::Register(&OnCreateMoveInternal);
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

    static bool IsClearToBone(uintptr_t localPawn, uintptr_t targetPawn, const Vec3& bonePos) {
        Vec3 eye;
        if (!CombatShared::GetEyePosition(localPawn, eye)) return false;

        const math::vector3 from{ eye.x, eye.y, eye.z };
        const math::vector3 to{ bonePos.x, bonePos.y, bonePos.z };

        auto filter = Tracing::MakeFilter(localPawn, 0x1c3003, 4);
        auto result = Tracing::Trace(from, to, filter);

        if (result.fraction >= 0.97f) return true;
        if (result.hitEntity == targetPawn) return true;
        return false;
    }

    static bool CheckBone(uintptr_t localPawn, uintptr_t targetPawn,
        const Vec3& bonePos, float cx, float cy, float radius)
    {
        Vec3 screen;
        if (!CombatShared::WorldToScreen(bonePos, screen)) return false;

        const float dx = screen.x - cx;
        const float dy = screen.y - cy;
        if ((dx * dx + dy * dy) >= radius * radius) return false;

        return IsClearToBone(localPawn, targetPawn, bonePos);
    }

    static bool CheckEnemy(uintptr_t localPawn, const CombatShared::Enemy& e,
        uint32_t hb, float cx, float cy)
    {
        constexpr float rHead = 8.0f;
        constexpr float rChest = 14.0f;
        constexpr float rStomach = 12.0f;
        constexpr float rPelvis = 12.0f;
        constexpr float rLimb = 10.0f;

        if ((hb & HB_HEAD) && CheckBone(localPawn, e.pawn, e.headPos, cx, cy, rHead)) return true;
        if ((hb & HB_NECK) && CheckBone(localPawn, e.pawn, e.neckPos, cx, cy, rHead)) return true;

        if (hb & HB_CHEST) {
            if (CheckBone(localPawn, e.pawn, e.chestPos, cx, cy, rChest)) return true;
            if (CheckBone(localPawn, e.pawn, e.stomachPos, cx, cy, rChest)) return true;
        }

        if ((hb & HB_STOMACH) && CheckBone(localPawn, e.pawn, e.stomachPos, cx, cy, rStomach)) return true;
        if ((hb & HB_PELVIS) && CheckBone(localPawn, e.pawn, e.pelvisPos, cx, cy, rPelvis)) return true;

        if (hb & HB_ARMS) {
            if (CheckBone(localPawn, e.pawn, e.leftArmPos, cx, cy, rLimb)) return true;
            if (CheckBone(localPawn, e.pawn, e.rightArmPos, cx, cy, rLimb)) return true;
        }

        if (hb & HB_LEGS) {
            if (CheckBone(localPawn, e.pawn, e.leftLegPos, cx, cy, rLimb)) return true;
            if (CheckBone(localPawn, e.pawn, e.rightLegPos, cx, cy, rLimb)) return true;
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
        const auto enemies = CombatShared::GetEnemiesCached();

        bool hasTarget = false;
        for (const auto& e : enemies) {
            if (e.health <= 0) continue;
            if (!e.pawn) continue;
            if (teamCheck && e.team == localTeam) continue;
            if (CheckEnemy(localPawn, e, hb, cx, cy)) { hasTarget = true; break; }
        }

        if (!hasTarget) { ClearOnTarget(); return; }

        // Keep the original acquisition time while we stay on target so the
        // delay is measured from when the crosshair first landed.
        if (!g_onTarget.load(std::memory_order_relaxed)
            || g_onTargetSince.load(std::memory_order_relaxed) == 0) {
            g_onTargetSince.store(GetTickCount64(), std::memory_order_relaxed);
        }
        g_onTarget.store(true, std::memory_order_relaxed);
    }
}
