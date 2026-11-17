#include "pch.h"
#include "Radar.h"
#include "../../../../config/OffsetConfig.h"
#include "../../../diagnostics/Log.h"
#include "../../../hooks/CreateMoveHook.h"
#include "../../combat/CombatShared.h"

namespace Radar {

    namespace {

        static volatile LONG g_enabled = 0;

        static int ReadTeam(uintptr_t pawn) {
            if (!pawn || !OffsetConfig::fields.m_iTeamNum) return 0;
            __try {
                return *reinterpret_cast<int*>(pawn + OffsetConfig::fields.m_iTeamNum);
            }
            __except (EXCEPTION_EXECUTE_HANDLER) {
                return 0;
            }
        }

        static void MarkSpotted(uintptr_t pawn) {
            if (!pawn || !OffsetConfig::fields.m_entitySpottedState) return;

            const uintptr_t state = pawn + OffsetConfig::fields.m_entitySpottedState;
            __try {
                if (OffsetConfig::fields.m_bSpotted) {
                    *reinterpret_cast<uint8_t*>(state + OffsetConfig::fields.m_bSpotted) = 1;
                }
                if (OffsetConfig::fields.m_bSpottedByMask) {
                    uint32_t mask[2] = { 0xffffffff, 0xffffffff };
                    memcpy(reinterpret_cast<void*>(state + OffsetConfig::fields.m_bSpottedByMask),
                        mask, sizeof(mask));
                }
            }
            __except (EXCEPTION_EXECUTE_HANDLER) {
            }
        }

        static void MarkVisibleEnemies(const std::vector<CombatShared::Enemy>& enemies, int localTeam) {
            __try {
                for (size_t i = 0; i < enemies.size(); i++) {
                    const auto& enemy = enemies[i];
                    if (!enemy.pawn) continue;
                    if (localTeam != 0 && enemy.team == localTeam) continue;
                    MarkSpotted(enemy.pawn);
                }
            }
            __except (EXCEPTION_EXECUTE_HANDLER) {
            }
        }

        static void OnCreateMove(void*) {
            if (g_enabled == 0) return;

            const uintptr_t localPawn = CombatShared::GetLocalPawn();
            if (!localPawn) return;

            const int localTeam = ReadTeam(localPawn);
            const auto enemies = CombatShared::GetEnemiesCached();
            MarkVisibleEnemies(enemies, localTeam);
        }
    }

    bool Initialize() {
        CreateMoveHook::Register(&OnCreateMove);
        Log("[Lavender] Radar: registered\n");
        return true;
    }

    void Shutdown() {
        g_enabled = 0;
    }

    bool IsEnabled() { return g_enabled != 0; }
    void SetEnabled(bool enabled) { InterlockedExchange(&g_enabled, enabled ? 1 : 0); }
}