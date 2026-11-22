#include "pch.h"
#include "PenCrosshair.h"
#include "../../combat/CombatShared.h"
#include "../../combat/WeaponData.h"
#include "../../../../config/OffsetConfig.h"
#include "../../../hooks/CreateMoveHook.h"
#include "../../../systems/Tracing.h"
#include "../../../diagnostics/Log.h"
#include "imgui.h"
#include <cmath>
#include <cstring>
#include <mutex>

namespace PenCrosshair {

    struct Snapshot {
        bool active = false;
        bool penetrable = false;
    };

    static std::mutex g_mtx;
    static Snapshot g_snapshot;
    static volatile LONG g_enabled = 0;
    static float g_opacity = 1.0f;
    static float g_penetrable[4] = { 0.35f, 1.00f, 0.55f, 1.00f };
    static float g_blocked[4] = { 1.00f, 0.30f, 0.30f, 1.00f };

    static bool IsUserPtr(uintptr_t p) {
        return p >= 0x10000 && p <= 0x00007FFFFFFFFFFFULL;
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

    static Vec3 ForwardFromAngles(const Vec3& angles) {
        constexpr float kDegToRad = 3.14159265359f / 180.0f;
        const float pitch = angles.x * kDegToRad;
        const float yaw = angles.y * kDegToRad;
        return Vec3(cosf(pitch) * cosf(yaw),
            cosf(pitch) * sinf(yaw),
            -sinf(pitch));
    }

    static bool RunWallPen(const Vec3& start, const Vec3& end, uintptr_t localPawn,
        int localTeam, const WeaponData::Entry& weapon)
    {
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
        Tracing::TraceBullet(&trace, (float)weapon.damage, weapon.penetration,
            weapon.rangeModifier, 5, localTeam, 0);

        const int numHits = trace.numHits;
        if (numHits <= 0) return false;

        const uintptr_t hitArray = (uintptr_t)trace.hitArrayPointer;
        const auto* last = reinterpret_cast<const Tracing::BulletEntry*>(
            hitArray + (uintptr_t)(numHits - 1) * sizeof(Tracing::BulletEntry));
        if (!last) return false;

        /* TraceBullet already ran the full penetration pass. A blocked bullet
           leaves the final entry at damage 0; otherwise its damage is the
           remaining damage after the last surface. */
        const bool blocked = last->damage <= 0.0f;
        const float damage = last->damage;
        const bool result = !blocked && damage > 0.0f;

        static ULONGLONG s_lastLog = 0;
        const ULONGLONG now = GetTickCount64();
        if (now - s_lastLog > 1000) {
            s_lastLog = now;
            const auto* firstEntry = reinterpret_cast<const Tracing::BulletEntry*>(hitArray);
            Log("[pen] hits=%d handled=%d blocked=%d dmg=%.1f base=%d pen=%.2f hs=%.2f count=%d result=%d e0dmg=%.1f e0flags=%X\n",
                numHits, blocked ? numHits - 1 : numHits, blocked ? 1 : 0, damage,
                weapon.damage, weapon.penetration, weapon.headshotMultiplier,
                last->maxSecondary, result ? 1 : 0,
                firstEntry ? firstEntry->damage : -1.0f,
                firstEntry ? (unsigned)firstEntry->flags : 0u);
        }
        return result;
    }

    static bool EvaluateCrosshair(const Vec3& start, const Vec3& end, uintptr_t localPawn,
        int localTeam, const WeaponData::Entry& weapon)
    {
        if (!WeaponData::IsGun(weapon) || weapon.damage <= 0 || weapon.range <= 0.0f) {
            return false;
        }

        Tracing::Filter filter = Tracing::MakeFilter(localPawn, 0x1c3003, 4);
        const Tracing::Result hit = Tracing::Trace(
            math::vector3(start.x, start.y, start.z),
            math::vector3(end.x, end.y, end.z), filter);

        if (hit.fraction >= 0.97f) return true;

        const uintptr_t entity = hit.hitEntity;
        if (IsUserPtr(entity)) {
            const char* schema = CombatShared::GetSchemaName(entity);
            if (schema && strstr(schema, "PlayerPawn")) {
                const int health = ReadI32(entity + OffsetConfig::fields.m_iHealth);
                const int lifeState = (int)ReadU8(entity + OffsetConfig::fields.m_lifeState);
                if (health > 0 && health <= 100 && lifeState == 0) return true;
            }
        }

        return RunWallPen(start, end, localPawn, localTeam, weapon);
    }

    static void StoreSnapshot(bool active, bool penetrable) {
        std::lock_guard<std::mutex> lock(g_mtx);
        g_snapshot.active = active;
        g_snapshot.penetrable = penetrable;
    }

    static void OnCreateMove(void* cmd) {
        (void)cmd;

        if (g_enabled == 0) return;

        const uintptr_t localPawn = CombatShared::GetLocalPawn();
        if (!IsUserPtr(localPawn)) {
            StoreSnapshot(false, false);
            return;
        }

        if (ReadI32(localPawn + OffsetConfig::fields.m_iHealth) <= 0 ||
            (int)ReadU8(localPawn + OffsetConfig::fields.m_lifeState) != 0) {
            StoreSnapshot(false, false);
            return;
        }

        Vec3 eye;
        if (!CombatShared::GetEyePosition(localPawn, eye)) {
            StoreSnapshot(false, false);
            return;
        }

        if (!OffsetConfig::globals.dwViewAngles) {
            StoreSnapshot(false, false);
            return;
        }
        const Vec3 view = ReadVec3(OffsetConfig::globals.dwViewAngles);

        WeaponData::Entry weapon;
        if (!WeaponData::ReadActive(weapon) ||
            !WeaponData::IsGun(weapon) || weapon.range <= 0.0f) {
            StoreSnapshot(false, false);
            return;
        }

        const int localTeam = (int)ReadU8(localPawn + OffsetConfig::fields.m_iTeamNum);
        const Vec3 forward = ForwardFromAngles(view);
        const Vec3 endPoint = eye + forward * weapon.range;
        const bool penetrable = EvaluateCrosshair(eye, endPoint, localPawn, localTeam, weapon);

        StoreSnapshot(true, penetrable);
    }

    void RenderOverlay() {
        if (g_enabled == 0) return;

        Snapshot snap;
        float opacity = 1.0f;
        float color[4] = {};

        {
            std::lock_guard<std::mutex> lock(g_mtx);
            snap = g_snapshot;
            opacity = g_opacity;
            memcpy(color, snap.penetrable ? g_penetrable : g_blocked, sizeof(color));
        }

        if (!snap.active) return;

        ImDrawList* dl = ImGui::GetBackgroundDrawList();
        if (!dl) return;

        const ImGuiIO& io = ImGui::GetIO();
        const float cx = io.DisplaySize.x * 0.5f;
        const float cy = io.DisplaySize.y * 0.5f;

        const ImU32 drawColor = ImGui::GetColorU32(
            ImVec4(color[0], color[1], color[2], color[3] * opacity));

        constexpr float kHalf = 4.0f;

        dl->AddRectFilled(ImVec2(cx - kHalf, cy - kHalf),
            ImVec2(cx + kHalf, cy + kHalf), drawColor);
    }

    bool Initialize() {
        CreateMoveHook::Register(&OnCreateMove);
        Log("[PenCrosshair] tick pipeline registered\n");
        return true;
    }

    void Shutdown() {
        InterlockedExchange(&g_enabled, 0);
        std::lock_guard<std::mutex> lock(g_mtx);
        g_snapshot = Snapshot{};
    }

    bool IsEnabled() { return g_enabled != 0; }

    void SetEnabled(bool enabled) {
        InterlockedExchange(&g_enabled, enabled ? 1 : 0);
    }

    float GetOpacity() {
        std::lock_guard<std::mutex> lock(g_mtx);
        return g_opacity;
    }

    void SetOpacity(float opacity) {
        if (opacity < 0.0f) opacity = 0.0f;
        if (opacity > 1.0f) opacity = 1.0f;
        std::lock_guard<std::mutex> lock(g_mtx);
        g_opacity = opacity;
    }

    void GetPenetrableColor(float out[4]) {
        if (!out) return;
        std::lock_guard<std::mutex> lock(g_mtx);
        memcpy(out, g_penetrable, sizeof(g_penetrable));
    }

    void SetPenetrableColor(const float color[4]) {
        if (!color) return;
        std::lock_guard<std::mutex> lock(g_mtx);
        memcpy(g_penetrable, color, sizeof(g_penetrable));
    }

    void GetBlockedColor(float out[4]) {
        if (!out) return;
        std::lock_guard<std::mutex> lock(g_mtx);
        memcpy(out, g_blocked, sizeof(g_blocked));
    }

    void SetBlockedColor(const float color[4]) {
        if (!color) return;
        std::lock_guard<std::mutex> lock(g_mtx);
        memcpy(g_blocked, color, sizeof(g_blocked));
    }

}