#include "pch.h"
#include "Effects.h"
#include "../../../../config/OffsetConfig.h"
#include "../../../diagnostics/Log.h"
#include "../../../hooks/CreateMoveHook.h"
#include "../../../math/math.hpp"
#include "../../../systems/Tracing.h"
#include "../../../systems/GameEvents.h"
#include "../../combat/CombatShared.h"
#include "../particles/Particles.h"
#include "../skybox/Skybox.h"

namespace Effects {

    namespace {

        constexpr const char* kTracerPath = "particles/embedded/tracer.vpcf";
        constexpr const char* kDeathPath = "particles/embedded/fade.vpcf";
        constexpr int kMaxPending = 16;

        struct PendingTracer {
            Vec3 start;
            Vec3 end;
        };

        static volatile LONG g_tracerEnabled = 0;
        static float g_tracerColor[4] = { 1.0f, 0.85f, 0.35f, 1.0f };
        static float g_tracerDuration = 0.4f;

        static volatile LONG g_deathEnabled = 0;
        static float g_deathColor[4] = { 0.68f, 0.75f, 1.0f, 1.0f };
        static volatile LONG g_deathListener = 0;
        static volatile LONG g_deathCreatedLog = 0;
        static volatile LONG g_deathFailedLog = 0;

        static uintptr_t g_lastPawn = 0;
        static int g_lastShots = 0;

        static PendingTracer g_pending[kMaxPending];
        static volatile LONG g_pendingCount = 0;

        static volatile LONG g_tracerCreatedLog = 0;
        static volatile LONG g_tracerFailedLog = 0;
        static volatile LONG g_tracerUnavailableLog = 0;

        static int ReadShotsFired(uintptr_t pawn) {
            if (!pawn || !OffsetConfig::fields.m_iShotsFired) return 0;
            __try {
                return *reinterpret_cast<int*>(pawn + OffsetConfig::fields.m_iShotsFired);
            }
            __except (EXCEPTION_EXECUTE_HANDLER) {
                return 0;
            }
        }

        static Vec3 ReadEyeAngles(uintptr_t pawn) {
            if (!pawn || !OffsetConfig::fields.m_angEyeAngles) return Vec3();
            __try {
                return *reinterpret_cast<Vec3*>(pawn + OffsetConfig::fields.m_angEyeAngles);
            }
            __except (EXCEPTION_EXECUTE_HANDLER) {
                return Vec3();
            }
        }

        static void QueueTracer(uintptr_t localPawn) {
            if (g_pendingCount >= kMaxPending) return;

            Vec3 eye;
            if (!CombatShared::GetEyePosition(localPawn, eye)) return;

            const Vec3 angles = ReadEyeAngles(localPawn);
            math::vector3 forward;
            math::vector3(angles.x, angles.y, angles.z).to_directions(&forward, nullptr, nullptr);

            const Vec3 start(eye.x, eye.y, eye.z);
            Vec3 end = start + Vec3(forward.x, forward.y, forward.z) * 8192.0f;

            const Tracing::Filter filter = Tracing::MakeFilter(localPawn, 0x1c3003, 4);
            const Tracing::Result result = Tracing::Trace(
                math::vector3(start.x, start.y, start.z),
                math::vector3(end.x, end.y, end.z), filter);
            if (result.fraction < 1.0f) {
                end = Vec3(result.position.x, result.position.y, result.position.z);
            }

            const LONG slot = InterlockedIncrement(&g_pendingCount) - 1;
            if (slot < 0 || slot >= kMaxPending) {
                InterlockedDecrement(&g_pendingCount);
                return;
            }
            g_pending[slot].start = start;
            g_pending[slot].end = end;
        }

        static void FlushTracers() {
            const LONG count = g_pendingCount;
            if (count <= 0) return;

            if (!Particles::IsReady()) {
                if (InterlockedExchange(&g_tracerUnavailableLog, 1) == 0) {
                    Log("[Lavender] Tracer: particle hooks unavailable\n");
                }
                InterlockedExchange(&g_pendingCount, 0);
                return;
            }

            const LONG drain = count > kMaxPending ? kMaxPending : count;
            for (LONG i = 0; i < drain; i++) {
                const PendingTracer tracer = g_pending[i];

                const int effect = Particles::Create(kTracerPath);
                if (effect < 0) {
                    if (InterlockedExchange(&g_tracerFailedLog, 1) == 0) {
                        Log("[Lavender] Tracer: particle create FAILED\n");
                    }
                    continue;
                }

                const float cpStart[3] = { tracer.start.x, tracer.start.y, tracer.start.z };
                const float cpEnd[3] = { tracer.end.x, tracer.end.y, tracer.end.z };
                const float cpColor[3] = {
                    g_tracerColor[0] * 255.0f,
                    g_tracerColor[1] * 255.0f,
                    g_tracerColor[2] * 255.0f
                };
                const float cpLifetime[3] = { g_tracerDuration, 0.0f, 0.0f };

                Particles::SetControlPoint(effect, 0, cpStart);
                Particles::SetControlPoint(effect, 1, cpEnd);
                Particles::SetControlPoint(effect, 2, cpColor);
                Particles::SetControlPoint(effect, 3, cpLifetime);

                if (InterlockedExchange(&g_tracerCreatedLog, 1) == 0) {
                    Log("[Lavender] Tracer: index=%d exists=%d\n", effect,
                        Particles::Exists(effect) ? 1 : 0);
                }
            }

            InterlockedExchange(&g_pendingCount, 0);
        }

        static void EnsureDeathListener();
        static void __fastcall OnPlayerHurt(void* event);

        static void OnCreateMove(void*) {
            __try {
                if (g_tracerEnabled == 0) {
                    g_lastPawn = 0;
                    g_lastShots = 0;
                    return;
                }

                const uintptr_t localPawn = CombatShared::GetLocalPawn();
                if (!localPawn) {
                    g_lastPawn = 0;
                    g_lastShots = 0;
                    return;
                }

                const int shots = ReadShotsFired(localPawn);
                if (localPawn != g_lastPawn) {
                    g_lastPawn = localPawn;
                    g_lastShots = shots;
                    return;
                }

                if (shots > g_lastShots) {
                    QueueTracer(localPawn);
                }

                g_lastShots = shots;
            }
            __except (EXCEPTION_EXECUTE_HANDLER) {
            }
        }

        static void OnFrameStage(int stage) {
            if (stage != 7) return;
            EnsureDeathListener();
            if (g_tracerEnabled == 0) {
                InterlockedExchange(&g_pendingCount, 0);
                return;
            }
            FlushTracers();
        }

        static int ReadTeam(uintptr_t pawn) {
            if (!pawn || !OffsetConfig::fields.m_iTeamNum) return 0;
            __try {
                return *reinterpret_cast<int*>(pawn + OffsetConfig::fields.m_iTeamNum);
            }
            __except (EXCEPTION_EXECUTE_HANDLER) {
                return 0;
            }
        }

        static void PlayDeathEffect(uintptr_t victimPawn) {
            const int effect = Particles::Create(kDeathPath);
            if (effect < 0) {
                if (InterlockedExchange(&g_deathFailedLog, 1) == 0) {
                    Log("[Lavender] Death: particle create FAILED\n");
                }
                return;
            }

            const float cpColor[3] = {
                g_deathColor[0] * 255.0f,
                g_deathColor[1] * 255.0f,
                g_deathColor[2] * 255.0f
            };

            Particles::SetControlPoint(effect, 2, cpColor);
            Particles::SetEntityBinding(effect, 0, victimPawn);
            Particles::SetEntityBinding(effect, 1, victimPawn);

            if (InterlockedExchange(&g_deathCreatedLog, 1) == 0) {
                Log("[Lavender] Death: index=%d exists=%d\n", effect,
                    Particles::Exists(effect) ? 1 : 0);
            }
        }

        static void EnsureDeathListener() {
            if (g_deathListener != 0 || !GameEvents::IsReady()) return;
            if (GameEvents::Add("player_hurt", &OnPlayerHurt)) {
                InterlockedExchange(&g_deathListener, 1);
                Log("[Lavender] Effects: death listener registered\n");
            }
        }

        static void __fastcall OnPlayerHurt(void* event) {
            __try {
                if (g_deathEnabled == 0) return;

                const uintptr_t eventAddr = reinterpret_cast<uintptr_t>(event);
                if (!eventAddr) return;

                const uintptr_t attacker = GameEvents::GetController(eventAddr, "attacker");
                const uintptr_t local = CombatShared::GetLocalController();
                if (!attacker || !local || attacker != local) return;

                if (GameEvents::GetInt(eventAddr, "health", 1) > 0) return;

                const uintptr_t victim = GameEvents::GetPawn(eventAddr, "userid");
                if (!victim || victim == CombatShared::GetLocalPawn()) return;

                const int victimTeam = ReadTeam(victim);
                const int localTeam = ReadTeam(CombatShared::GetLocalPawn());
                if (victimTeam != 0 && localTeam != 0 && victimTeam == localTeam) return;

                if (!Particles::IsReady()) return;
                PlayDeathEffect(victim);
            }
            __except (EXCEPTION_EXECUTE_HANDLER) {
            }
        }
    }

    bool Initialize() {
        Log("[Lavender] Effects: init begin\n");
        CreateMoveHook::Register(&OnCreateMove);
        Skybox::AddFrameStageCallback(&OnFrameStage);
        Log("[Lavender] Effects: callbacks registered\n");
        return true;
    }

    void Shutdown() {
        g_lastPawn = 0;
        g_lastShots = 0;
        InterlockedExchange(&g_pendingCount, 0);
    }

    bool  IsTracerEnabled() { return g_tracerEnabled != 0; }
    void  SetTracerEnabled(bool enabled) { InterlockedExchange(&g_tracerEnabled, enabled ? 1 : 0); }

    float* GetTracerColor() { return g_tracerColor; }
    void   SetTracerColor(const float color[4]) {
        g_tracerColor[0] = color[0];
        g_tracerColor[1] = color[1];
        g_tracerColor[2] = color[2];
        g_tracerColor[3] = color[3];
    }

    float GetTracerDuration() { return g_tracerDuration; }
    void  SetTracerDuration(float duration) { g_tracerDuration = duration; }

    bool  IsDeathEffectEnabled() { return g_deathEnabled != 0; }
    void  SetDeathEffectEnabled(bool enabled) { InterlockedExchange(&g_deathEnabled, enabled ? 1 : 0); }

    float* GetDeathEffectColor() { return g_deathColor; }
    void   SetDeathEffectColor(const float color[4]) {
        g_deathColor[0] = color[0];
        g_deathColor[1] = color[1];
        g_deathColor[2] = color[2];
        g_deathColor[3] = color[3];
    }
}