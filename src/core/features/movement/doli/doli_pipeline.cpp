#include "pch.h"
#include "doli_pipeline.h"
#include "doli_features.h"
#include "doli_velocity_hud.h"
#include "core/hooks/CreateMoveHook.h"
#include "core/features/combat/CombatShared.h"
#include "core/features/combat/legit/triggerbot/UsercmdLayout.h"
#include "core/systems/schemas/Schemas.h"
#include "../../../math/hash.hpp"
#include <cmath>

namespace Doli {

    static void OnCreateMove(void* cmdPtr) {
        auto* cmd = static_cast<UsercmdLayout*>(cmdPtr);
        if (!cmd) return;
        const std::uintptr_t wrapper = reinterpret_cast<std::uintptr_t>(cmd->pb.base);
        if (wrapper < 0x10000) return;
        auto* base = reinterpret_cast<proto::base_usercmd_pb*>(wrapper + 0x10);
        on_create_move(cmd, base);

        // Velocity HUD: record one sample per command tick.
        if (velocityHudSettings().enabled) {
            auto pawn = CombatShared::GetLocalPawn();
            if (pawn) {
                auto ms = Doli::rd<uintptr_t>(pawn + SCHEMA("C_BasePlayerPawn", "m_pMovementServices"_hash));
                auto v = Doli::rd<math::vector3>(pawn + SCHEMA("C_BaseEntity", "m_vecAbsVelocity"_hash));
                auto flags = Doli::rd<uint32_t>(pawn + SCHEMA("C_BaseEntity", "m_fFlags"_hash));
                float speed = std::sqrt(v.x*v.x + v.y*v.y);
                velocityHudPush(speed, v.z, (flags & 1) != 0);
            }
        }
    }

    bool Initialize() {
        CreateMoveHook::Register(&OnCreateMove);
        return true;
    }

    void Shutdown() {
        reset_all();
    }

} // namespace Doli
