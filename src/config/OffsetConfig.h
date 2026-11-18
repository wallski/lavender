#pragma once
#include <cstdint>
#include <string>

namespace OffsetConfig {
    struct Globals {
        uintptr_t dwEntityList = 0;
        uintptr_t dwLocalPlayerController = 0;
        uintptr_t dwLocalPlayerPawn = 0;
        uintptr_t dwViewMatrix = 0;
        uintptr_t dwGlobalVars = 0;
        uintptr_t dwGameRules = 0;
        uintptr_t dwInputSystem = 0;
        uintptr_t dwGameTraceManager = 0;
        uintptr_t dwCSGOInput = 0;
        uintptr_t dwViewAngles = 0;
    };

    struct Fields {
        uint32_t m_iHealth = 0;
        uint32_t m_iTeamNum = 0;
        uint32_t m_lifeState = 0;
        uint32_t m_vecOrigin = 0;
        uint32_t m_hPlayerPawn = 0;
        uint32_t m_bDormant = 0;
        uint32_t m_pGameSceneNode = 0;
        uint32_t m_vecAbsOrigin = 0;
        uint32_t m_angAbsRotation = 0;
        uint32_t m_vecViewOffset = 0;
        uint32_t m_bGunGameImmunity = 0;
        uint32_t m_bPawnIsAlive = 0;
        uint32_t m_fFlags = 0;
        uint32_t m_vecAbsVelocity = 0;
        uint32_t m_angEyeAngles = 0;
        uint32_t m_pAimPunchServices = 0;
        uint32_t m_pWeaponServices = 0;
        uint32_t m_pMovementServices = 0;
        uint32_t m_hActiveWeapon = 0;
        uint32_t m_modelState = 0;
        uint32_t m_pCollision = 0;
        uint32_t m_vecMins = 0;
        uint32_t m_vecMaxs = 0;
        uint32_t m_sSanitizedPlayerName = 0;
        uint32_t m_iClip1 = 0;
        uint32_t m_iMaxClip1 = 0;
        uint32_t m_szName = 0;
        uint32_t m_nSubclassID = 0;
        uint32_t m_flFlashBangTime = 0;
        uint32_t m_flFlashScreenshotAlpha = 0;
        uint32_t m_flFlashOverlayAlpha = 0;
        uint32_t m_flFlashMaxAlpha = 0;
        uint32_t m_flFlashDuration = 0;
        uint32_t m_ArmorValue = 0;
        uint32_t m_bHasHelmet = 0;
        uint32_t m_bHasDefuser = 0;
        uint32_t m_bIsScoped = 0;
        uint32_t m_bIsDefusing = 0;
        uint32_t m_iAccount = 0;
        uint32_t m_iPing = 0;
        uint32_t m_pInGameMoneyServices = 0;
        uint32_t m_pItemServices = 0;
        uint32_t m_hOwnerEntity = 0;
        uint32_t m_sceneNodeParent = 0;
        uint32_t m_fRoundStartTime = 0;
        uint32_t m_hObserverPawn = 0;
        uint32_t m_pObserverServices = 0;
        uint32_t m_hObserverTarget = 0;
        uint32_t m_steamID = 0;
        uint32_t m_gamePhase = 0;
        uint32_t m_iShotsFired = 0;
        uint32_t m_entitySpottedState = 0;
        uint32_t m_bSpotted = 0;
        uint32_t m_bSpottedByMask = 0;
        uint32_t m_predictableBaseAngle = 0;
        uint32_t m_unpredictableBaseAngle = 0;
        uint32_t m_flSimulationTime = 0;
        uint32_t m_vecVelocity = 0;
        uint32_t m_weaponMode = 0;
        uint32_t m_fAccuracyPenalty = 0;
        uint32_t m_flRecoilIndex = 0;
        uint32_t m_nNextPrimaryAttackTick = 0;
        uint32_t m_AttributeManager = 0;
        uint32_t m_Item = 0;
        uint32_t m_iItemDefinitionIndex = 0;
    };

    extern Globals globals;
    extern Fields  fields;
    extern bool    loaded;

    bool Load();
    void Resolve();
}