#pragma once
#include <cstdint>

namespace GeneratedOffsets {

    namespace Globals {
        constexpr uintptr_t dwEntityList = 0x270C680;
        constexpr uintptr_t dwLocalPlayerController = 0x252ED78;
        constexpr uintptr_t dwLocalPlayerPawn = 0x2557538;
        constexpr uintptr_t dwViewMatrix = 0x255CE50;
        constexpr uintptr_t dwGlobalVars = 0x2223AD0;
        constexpr uintptr_t dwGameRules = 0x2556E78;
        constexpr uintptr_t dwInputSystem = 0x46BC0;
        constexpr uintptr_t dwCSGOInput = 0x256CFE0;
        constexpr uintptr_t dwViewAngles = 0x256D668;
    }

    namespace Fields {
        constexpr uint32_t m_iHealth = 0x34C;
        constexpr uint32_t m_iTeamNum = 0x3E7;
        constexpr uint32_t m_lifeState = 0x354;
        constexpr uint32_t m_vecOrigin = 0x600;
        constexpr uint32_t m_hPlayerPawn = 0x92C;
        constexpr uint32_t m_bDormant = 0x103;
        constexpr uint32_t m_pGameSceneNode = 0x330;
        constexpr uint32_t m_vecAbsOrigin = 0xC8;
        constexpr uint32_t m_angAbsRotation = 0xD4;
        constexpr uint32_t m_vecViewOffset = 0xF60;
        constexpr uint32_t m_bGunGameImmunity = 0x3538;
        constexpr uint32_t m_bPawnIsAlive = 0x934;
        constexpr uint32_t m_fFlags = 0x3F4;
        constexpr uint32_t m_vecAbsVelocity = 0x3F8;
        constexpr uint32_t m_angEyeAngles = 0x3630;
        constexpr uint32_t m_pAimPunchServices = 0x1598;
        constexpr uint32_t m_pWeaponServices = 0x12F0;
        constexpr uint32_t m_pMovementServices = 0x1330;
        constexpr uint32_t m_hActiveWeapon = 0x60;
        constexpr uint32_t m_modelState = 0x140;
        constexpr uint32_t m_pCollision = 0x340;
        constexpr uint32_t m_vecMins = 0x40;
        constexpr uint32_t m_vecMaxs = 0x4C;
        constexpr uint32_t m_sSanitizedPlayerName = 0x878;
        constexpr uint32_t m_iClip1 = 0x1928;
        constexpr uint32_t m_iMaxClip1 = 0x4D0;
        constexpr uint32_t m_szName = 0x720;
        constexpr uint32_t m_nSubclassID = 0x380;
        constexpr uint32_t m_flFlashBangTime = 0x14FC;
        constexpr uint32_t m_flFlashScreenshotAlpha = 0x1500;
        constexpr uint32_t m_flFlashOverlayAlpha = 0x1504;
        constexpr uint32_t m_flFlashMaxAlpha = 0x150C;
        constexpr uint32_t m_flFlashDuration = 0x1510;
        constexpr uint32_t m_ArmorValue = 0x1F00;
        constexpr uint32_t m_bHasHelmet = 0x49;
        constexpr uint32_t m_bHasDefuser = 0x48;
        constexpr uint32_t m_bIsScoped = 0x1ED0;
        constexpr uint32_t m_bIsDefusing = 0x1ED2;
        constexpr uint32_t m_iAccount = 0x40;
        constexpr uint32_t m_iPing = 0x838;
        constexpr uint32_t m_pInGameMoneyServices = 0x818;
        constexpr uint32_t m_pItemServices = 0x12F8;
        constexpr uint32_t m_hOwnerEntity = 0x520;
        constexpr uint32_t m_sceneNodeParent = 0x38;
        constexpr uint32_t m_fRoundStartTime = 0x70;
        constexpr uint32_t m_hObserverPawn = 0x930;
        constexpr uint32_t m_pObserverServices = 0x1308;
        constexpr uint32_t m_hObserverTarget = 0x4C;
        constexpr uint32_t m_steamID = 0x788;
        constexpr uint32_t m_gamePhase = 0x84;
        constexpr uint32_t m_iShotsFired = 0x1EE8;
        constexpr uint32_t m_entitySpottedState = 0x1EB8;
        constexpr uint32_t m_bSpotted = 0x8;
        constexpr uint32_t m_bSpottedByMask = 0xC;
        constexpr uint32_t m_predictableBaseAngle = 0x50;
        constexpr uint32_t m_unpredictableBaseAngle = 0xA4;
        constexpr uint32_t m_flSimulationTime = 0x3B8;
        constexpr uint32_t m_vecVelocity = 0x430;
        constexpr uint32_t m_weaponMode = 0x1A40;
        constexpr uint32_t m_fAccuracyPenalty = 0x1A58;
        constexpr uint32_t m_flRecoilIndex = 0x1A68;
        constexpr uint32_t m_nNextPrimaryAttackTick = 0x1918;
        constexpr uint32_t m_AttributeManager = 0x1290;
        constexpr uint32_t m_Item = 0x50;
        constexpr uint32_t m_iItemDefinitionIndex = 0x1BA;
    }

    namespace WeaponVData {
        constexpr uint32_t m_WeaponType = 0x520;
        constexpr uint32_t m_WeaponCategory = 0x524;
        constexpr uint32_t m_szName = 0x720;
        constexpr uint32_t m_bMeleeWeapon = 0x71C;
        constexpr uint32_t m_bHasBurstMode = 0x71D;
        constexpr uint32_t m_bIsRevolver = 0x71E;
        constexpr uint32_t m_bIsFullAuto = 0x72D;
        constexpr uint32_t m_bUnzoomsAfterShot = 0x7F0;
        constexpr uint32_t m_nNumBullets = 0x730;
        constexpr uint32_t m_nPrimaryReserveAmmoMax = 0x714;
        constexpr uint32_t m_flCycleTime = 0x738;
        constexpr uint32_t m_flSpread = 0x750;
        constexpr uint32_t m_flInaccuracyCrouch = 0x758;
        constexpr uint32_t m_flInaccuracyStand = 0x760;
        constexpr uint32_t m_flInaccuracyJump = 0x768;
        constexpr uint32_t m_flInaccuracyLand = 0x770;
        constexpr uint32_t m_flInaccuracyLadder = 0x778;
        constexpr uint32_t m_flInaccuracyFire = 0x780;
        constexpr uint32_t m_flInaccuracyMove = 0x788;
        constexpr uint32_t m_flInaccuracyReload = 0x7C0;
        constexpr uint32_t m_nDamage = 0x820;
        constexpr uint32_t m_flHeadshotMultiplier = 0x824;
        constexpr uint32_t m_flArmorRatio = 0x828;
        constexpr uint32_t m_flPenetration = 0x82C;
        constexpr uint32_t m_flRange = 0x830;
        constexpr uint32_t m_flRangeModifier = 0x834;
    }

    namespace C4 {
        constexpr uint32_t m_bBombTicking = 0x1288;
        constexpr uint32_t m_nBombSite = 0x128C;
        constexpr uint32_t m_flC4Blow = 0x12B8;
        constexpr uint32_t m_bHasExploded = 0x12BD;
        constexpr uint32_t m_flTimerLength = 0x12C0;
        constexpr uint32_t m_bBeingDefused = 0x12C4;
        constexpr uint32_t m_flDefuseLength = 0x12D4;
        constexpr uint32_t m_flDefuseCountDown = 0x12D8;
        constexpr uint32_t m_bBombDefused = 0x12DC;
    }

}
