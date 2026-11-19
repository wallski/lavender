#include "pch.h"
#include "ConfigManager.h"
#include "../features/visuals/chams/Chams.h"
#include "../features/visuals/chams/Materials.h"
#include "../features/visuals/glow/Glow.h"
#include "../features/visuals/esp/Esp.h"
#include "../features/visuals/removals/Removals.h"
#include "../features/visuals/skybox/Skybox.h"
#include "../features/visuals/world/World.h"
#include "../features/visuals/effects/Effects.h"
#include "../features/visuals/radar/Radar.h"
#include "../features/visuals/spotify/Spotify.h"
#include "../features/visuals/bombtimer/BombTimer.h"
#include "../features/visuals/thirdperson/ThirdPerson.h"
#include "../features/visuals/backtrack/Backtrack.h"
#include "../features/combat/Lagcomp.h"
#include "../features/combat/legit/triggerbot/Triggerbot.h"
#include "../features/combat/legit/aim/Aim.h"
#include "../features/combat/legit/rcs/Rcs.h"
#include "../features/combat/semirage/SemiRage.h"
#include "../features/visuals/grenade/Grenade.h"
#include "../features/visuals/grenade/GrenadeHelper.h"
#include "../features/movement/Movement.h"
#include "../features/skins/Skins.h"
#include "../features/skins/SkinCatalog.h"
#include "../features/skins/Gloves.h"
#include "../features/skins/Agents.h"
#include "../diagnostics/Log.h"
#include "../../render/Renderer.h"
#include "../../render/Style.h"
#include <ShlObj.h>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <algorithm>

#pragma comment(lib, "shell32.lib")

namespace ConfigManager {

    struct EspData {
        bool enabled = false;
        bool teamCheck = true;
        bool boxEnabled = true;
        int boxStyle = 1;
        bool boxFill = false;
        bool boxOutline = true;
        float boxCornerLength = 8.0f;
        float boxVisible[4] = { 0.659f, 0.333f, 0.969f, 1.00f };
        float boxOccluded[4] = { 1.000f, 0.400f, 0.400f, 1.00f };
        float boxFillColor[4] = { 0.659f, 0.333f, 0.969f, 0.25f };

        bool healthEnabled = false;
        int healthPosition = 0;
        int healthStyle = 0;
        float healthColor[4] = { 0.659f, 0.333f, 0.969f, 1.00f };
        float healthLow[4] = { 1.00f, 0.25f, 0.25f, 1.00f };
        float healthHigh[4] = { 0.30f, 1.00f, 0.30f, 1.00f };
        bool healthShowValue = true;
        float healthThickness = 3.0f;

        bool ammoEnabled = false;
        int ammoPosition = 2;
        float ammoColor[4] = { 1.00f, 1.00f, 1.00f, 1.00f };
        bool ammoShowValue = true;
        float ammoThickness = 3.0f;

        bool nameEnabled = false;
        int namePosition = 0;
        float nameColor[4] = { 1.00f, 1.00f, 1.00f, 1.00f };
        float nameOccluded[4] = { 0.850f, 0.500f, 0.500f, 1.00f };

        bool skeletonEnabled = false;
        float skeletonColor[4] = { 0.659f, 0.333f, 0.969f, 1.00f };
        float skeletonOccluded[4] = { 1.000f, 0.400f, 0.400f, 1.00f };
        float skeletonThickness = 1.5f;
        bool skeletonDebug = false;

        bool fovCircleEnabled = false;
        float fovCircleColor[4] = { 0.659f, 0.333f, 0.969f, 0.85f };

        bool weaponEnabled = false;
        float weaponColor[4] = { 1.00f, 1.00f, 1.00f, 1.00f };
        float weaponOccluded[4] = { 0.850f, 0.500f, 0.500f, 1.00f };

        bool flagsEnabled = false;
        int flags = 0x82;

        bool oofEnabled = false;
        float oofRadiusX = 200.0f;
        float oofRadiusY = 200.0f;
        float oofWidth = 20.0f;
        float oofHeight = 15.0f;
        float oofVisible[4] = { 1.000f, 0.671f, 0.918f, 1.00f };
        float oofOccluded[4] = { 0.678f, 0.753f, 1.000f, 1.00f };

        bool itemOverlayEnabled = false;
        bool itemOverlayText = true;
        bool itemOverlayDistance = true;
        float itemOverlayMaxDistance = 30.0f;
        float itemOverlayColor[4] = { 1.00f, 1.00f, 1.00f, 1.00f };

        bool spectatorListEnabled = false;
        float spectatorListColor[4] = { 0.659f, 0.333f, 0.969f, 1.00f };
        float spectatorListX = -1.0f;
        float spectatorListY = -1.0f;

        bool radarEnabled = false;
    };

    struct BacktrackData {
        bool enabled = false;
        bool teamCheck = true;
        float visibleColor[4] = { 0.659f, 0.333f, 0.969f, 1.00f };
        float occludedColor[4] = { 1.000f, 0.400f, 0.400f, 1.00f };
        float thickness = 1.5f;
    };

    struct MovementData {
        bool bhop = false;
        bool quickPeek = false;
        int quickPeekMode = 0;
        int quickPeekKey = 'C';
        float quickPeekColor[4] = { 0.659f, 0.333f, 0.969f, 0.90f };
    };

    struct SkinEntryData {
        int   defIndex = 0;
        int   team = 0;
        int   kit = 0;
        float wear = 0.0f;
        int   seed = 0;
        int   model = 0;
    };

    struct SkinsData {
        std::vector<SkinEntryData> entries;
    };

    struct GlovesEntryData {
        int   team = 0;
        int   model = 0;
        int   kit = 0;
        float wear = 0.0f;
        int   seed = 0;
    };

    struct GlovesData {
        std::vector<GlovesEntryData> entries;
    };

    struct AgentsData {
        int  defT = 0;
        int  defCT = 0;
    };

    struct MiscData {
        bool removalsFlash = false;
        bool removalsSmoke = false;

        bool grenadeEnabled = true;
        bool grenadeBounces = true;
        bool grenadeLanding = true;
        bool grenadeAura = true;
        float grenadeColor[4] = { 0.36f, 0.85f, 0.55f, 0.95f };
        float grenadeSmokeColor[4] = { 0.86f, 0.88f, 0.94f, 0.95f };
        float grenadeFireColor[4] = { 1.00f, 0.47f, 0.14f, 0.95f };
        float grenadeThickness = 2.0f;

        bool bombTimerEnabled = false;
        bool bombTimerHud = false;
        bool bombTimerDefuse = true;
        bool bombTimerSite = true;
        float bombTimerScale = 1.0f;
        float bombTimerColor[4] = { 1.0f, 0.25f, 0.25f, 1.0f };
        float bombTimerDefuseColor[4] = { 0.25f, 0.85f, 0.35f, 1.0f };

        bool skyboxEnabled = false;
        int skyboxIndex = 0;

        bool fogEnabled = false;
        float fogDensity = 0.5f;
        float fogAnisotropy = 0.5f;
        float fogDrawDistance = 8000.0f;
        float fogColor[4] = { 0.627f, 0.686f, 0.824f, 1.0f };

        bool bloomEnabled = false;
        float bloomValue = 2.0f;

        bool gammaEnabled = false;
        float gammaValue = 2.2f;

        bool dofEnabled = false;
        float dofNearBlurry = 0.0f;
        float dofNearCrisp = 5.0f;
        float dofFarCrisp = 600.0f;
        float dofFarBlurry = 1400.0f;

        bool wetnessEnabled = false;
        float wetnessDensity = 1.8f;
        float wetnessSpeed = 0.8f;

        bool windEnabled = false;
        float windStrength = 3.0f;
        float windDirection = 0.0f;
        float windTurbulence = 1.0f;

        bool weatherEnabled = false;
        int weatherType = 0;
        float weatherColor[4] = { 0.459f, 0.471f, 0.557f, 0.565f };

        bool tracerEnabled = false;
        float tracerColor[4] = { 1.0f, 0.85f, 0.35f, 1.0f };
        float tracerDuration = 0.4f;

        bool deathEffectEnabled = false;
        float deathEffectColor[4] = { 0.68f, 0.75f, 1.0f, 1.0f };

        bool spotifyEnabled = false;
        float spotifyAccent[4] = { 0.12f, 0.73f, 0.33f, 1.0f };
        float spotifyX = -1.0f;
        float spotifyY = -1.0f;
        float spotifyBackground = 0.78f;
        float spotifyRadius = 6.0f;
        bool spotifyProgress = true;
        bool spotifyTime = true;
        bool spotifyArtist = true;

        bool thirdPersonEnabled = false;
        int thirdPersonKey = VK_MBUTTON;
        float thirdPersonDistance = 85.0f;

        bool triggerEnabled = false;
        int triggerKey = VK_XBUTTON2;
        bool triggerTeamCheck = true;
        uint32_t triggerHitboxes = 1;
        int triggerDelay = 60;
        bool triggerSeedTrigger = false;

        bool aimEnabled = false;
        int aimKey = VK_XBUTTON1;
        bool aimTeamCheck = true;
        uint32_t aimHitboxes = 1;
        float aimFov = 5.0f;
        int aimSmooth = 3;
        bool aimMultiPoint = true;
        float aimMultiPointScale = 35.0f;
        bool aimHumanize = true;
        float aimHumanizeAmount = 0.10f;
        int aimPriority = 0;

        bool rcsEnabled = false;
        float rcsPitch = 100.0f;
        float rcsYaw = 100.0f;
        int rcsStartBullet = 1;
        float rcsDampening = 0.0f;

        float combatMinDamage[6] = { 25.0f, 20.0f, 30.0f, 15.0f, 50.0f, 25.0f };
        float combatHitchance[6] = { 60.0f, 60.0f, 60.0f, 40.0f, 70.0f, 60.0f };
        float combatFov[6] = { 20.0f, 25.0f, 30.0f, 20.0f, 15.0f, 20.0f };

        bool combatEnabled = false;
        int combatShotDelay = 0;
        int combatSmoothing = 30;
        int combatReactionTime = 60;
        uint32_t combatHitboxes = 1;
        bool combatAutoFire = true;
        bool combatAutoScope = true;
        bool combatAutoStop = true;
        bool combatAutoWall = true;

        bool penCrosshairEnabled = false;
        float penCrosshairOpacity = 1.0f;
        float penCrosshairPenetrable[4] = { 0.35f, 1.00f, 0.55f, 1.00f };
        float penCrosshairBlocked[4] = { 1.00f, 0.30f, 0.30f, 1.00f };

        int menuKey = VK_INSERT;
        int unloadKey = VK_END;
        float accent[3] = { 0.659f, 0.333f, 0.969f };
    };

    struct HelperData {
        bool enabled = false;
        bool visible = true;
        float radius = 28.0f;
        float thickness = 2.0f;
        float textSize = 13.0f;
        int addKey = VK_F4;
        int deleteKey = VK_F6;
        bool filter[4] = { true, true, true, true };
        float circleColor[4] = { 0.30f, 0.55f, 1.00f, 0.75f };
        float activeColor[4] = { 0.20f, 1.00f, 0.45f, 0.95f };
        float lineColor[4] = { 1.00f, 1.00f, 1.00f, 0.65f };
        float textColor[4] = { 1.00f, 1.00f, 1.00f, 0.95f };
    };

    static std::string g_directory;
    static std::string g_currentName = "default";
    static volatile LONG g_configActive = 0;
    static volatile LONG g_reapplyPending = 0;

    static std::string GetDocumentsPath() {
        PWSTR widePath = nullptr;
        HRESULT hr = SHGetKnownFolderPath(FOLDERID_Documents, KF_FLAG_DEFAULT, nullptr, &widePath);

        if (SUCCEEDED(hr) && widePath) {
            char narrow[MAX_PATH] = {};
            WideCharToMultiByte(CP_UTF8, 0, widePath, -1, narrow, MAX_PATH, nullptr, nullptr);
            CoTaskMemFree(widePath);
            if (narrow[0] != '\0') {
                return std::string(narrow);
            }
        }

        char userProfile[MAX_PATH] = {};
        DWORD len = GetEnvironmentVariableA("USERPROFILE", userProfile, MAX_PATH);
        if (len > 0 && len < MAX_PATH) {
            return std::string(userProfile) + "\\Documents";
        }

        return ".";
    }

    static std::string PathFor(const std::string& name) {
        return g_directory + "\\" + name + ".lav";
    }

    static bool ParseBool(const std::string& s) {
        return s == "1" || s == "true";
    }

    static float ParseFloat(const std::string& s, float fallback) {
        try { return std::stof(s); }
        catch (...) { return fallback; }
    }

    static int ParseInt(const std::string& s, int fallback) {
        try { return std::stoi(s); }
        catch (...) { return fallback; }
    }

    static bool ParseChamsKey(const std::string& key, const std::string& val) {
        static const char* targetKeys[] = {
            "enemy", "team", "local", "local_weapon", "enemy_ragdoll", "team_ragdoll", "local_ragdoll",
            "item_pistol", "item_smg", "item_rifle", "item_shotgun", "item_sniper", "item_other"
        };
        static const char* layerKeys[] = { "primary", "secondary", "overlay" };

        for (int t = 0; t < (int)Chams::Target::Count; ++t) {
            const std::string targetBase = std::string("chams.") + targetKeys[t] + ".";
            if (key == targetBase + "enabled") {
                Chams::SetTargetEnabled((Chams::Target)t, ParseBool(val));
                return true;
            }

            for (int l = 0; l < (int)Chams::Layer::Count; ++l) {
                const std::string layerBase = targetBase + layerKeys[l] + ".";
                if (key.rfind(layerBase, 0) != 0) continue;

                const std::string field = key.substr(layerBase.size());
                const Chams::Target target = (Chams::Target)t;
                const Chams::Layer layer = (Chams::Layer)l;

                if (field == "enabled") {
                    Chams::SetLayerEnabled(target, layer, ParseBool(val));
                }
                else if (field == "material") {
                    Chams::SetLayerMaterial(target, layer, ParseInt(val, Chams::GetLayerMaterial(target, layer)));
                }
                else if (field == "occluded") {
                    Chams::SetLayerOccluded(target, layer, ParseBool(val));
                }
                else if (field.rfind("color_", 0) == 0) {
                    float color[4];
                    memcpy(color, Chams::GetLayerColor(target, layer), sizeof(color));
                    if      (field == "color_r") color[0] = ParseFloat(val, color[0]);
                    else if (field == "color_g") color[1] = ParseFloat(val, color[1]);
                    else if (field == "color_b") color[2] = ParseFloat(val, color[2]);
                    else if (field == "color_a") color[3] = ParseFloat(val, color[3]);
                    else return false;
                    Chams::SetLayerColor(target, layer, color);
                }
                else {
                    return false;
                }

                return true;
            }
        }

        const Chams::Target enemy = Chams::Target::Enemy;
        const Chams::Layer primary = Chams::Layer::Primary;

        if (key == "chams.enabled") Chams::SetTargetEnabled(enemy, ParseBool(val));
        else if (key == "chams.material") Chams::SetLayerMaterial(enemy, primary, ParseInt(val, Chams::GetLayerMaterial(enemy, primary)));
        else if (key == "chams.occluded") Chams::SetLayerOccluded(enemy, primary, ParseBool(val));
        else if (key.rfind("chams.color_", 0) == 0) {
            float color[4];
            memcpy(color, Chams::GetLayerColor(enemy, primary), sizeof(color));
            if      (key == "chams.color_r") color[0] = ParseFloat(val, color[0]);
            else if (key == "chams.color_g") color[1] = ParseFloat(val, color[1]);
            else if (key == "chams.color_b") color[2] = ParseFloat(val, color[2]);
            else if (key == "chams.color_a") color[3] = ParseFloat(val, color[3]);
            else return false;
            Chams::SetLayerColor(enemy, primary, color);
        }
        else {
            return false;
        }

        return true;
    }

    static bool ParseGlowKey(const std::string& key, const std::string& val) {
        static const char* targetKeys[] = {
            "enemy", "team", "local", "enemy_ragdoll", "team_ragdoll", "local_ragdoll",
            "item_pistol", "item_smg", "item_rifle", "item_shotgun", "item_sniper", "item_other"
        };

        for (int t = 0; t < (int)Glow::Target::Count; ++t) {
            const std::string base = std::string("glow.") + targetKeys[t] + ".";
            if (key.rfind(base, 0) != 0) continue;

            const std::string field = key.substr(base.size());
            const Glow::Target target = (Glow::Target)t;

            if (field == "enabled") {
                Glow::SetEnabled(target, ParseBool(val));
            }
            else if (field.rfind("color_", 0) == 0) {
                float color[4];
                memcpy(color, Glow::GetColor(target), sizeof(color));
                if      (field == "color_r") color[0] = ParseFloat(val, color[0]);
                else if (field == "color_g") color[1] = ParseFloat(val, color[1]);
                else if (field == "color_b") color[2] = ParseFloat(val, color[2]);
                else if (field == "color_a") color[3] = ParseFloat(val, color[3]);
                else return false;
                Glow::SetColor(target, color);
            }
            else {
                return false;
            }

            return true;
        }

        return false;
    }

    static void ParseBacktrackKey(const std::string& key, const std::string& val, BacktrackData& d) {
        if (key == "backtrack.enabled") d.enabled = ParseBool(val);
        else if (key == "backtrack.team_check") d.teamCheck = ParseBool(val);
        else if (key == "backtrack.color_r") d.visibleColor[0] = ParseFloat(val, d.visibleColor[0]);
        else if (key == "backtrack.color_g") d.visibleColor[1] = ParseFloat(val, d.visibleColor[1]);
        else if (key == "backtrack.color_b") d.visibleColor[2] = ParseFloat(val, d.visibleColor[2]);
        else if (key == "backtrack.color_a") d.visibleColor[3] = ParseFloat(val, d.visibleColor[3]);
        else if (key == "backtrack.occluded_r") d.occludedColor[0] = ParseFloat(val, d.occludedColor[0]);
        else if (key == "backtrack.occluded_g") d.occludedColor[1] = ParseFloat(val, d.occludedColor[1]);
        else if (key == "backtrack.occluded_b") d.occludedColor[2] = ParseFloat(val, d.occludedColor[2]);
        else if (key == "backtrack.occluded_a") d.occludedColor[3] = ParseFloat(val, d.occludedColor[3]);
        else if (key == "backtrack.thickness") d.thickness = ParseFloat(val, d.thickness);
    }

    static bool ParseEspKey(const std::string& key, const std::string& val, EspData& d) {
        if (key == "esp.enabled") d.enabled = ParseBool(val);
        else if (key == "esp.team_check") d.teamCheck = ParseBool(val);
        else if (key == "esp.box_enabled") d.boxEnabled = ParseBool(val);
        else if (key == "esp.box_style") d.boxStyle = ParseInt(val, d.boxStyle);
        else if (key == "esp.box_fill") d.boxFill = ParseBool(val);
        else if (key == "esp.box_outline") d.boxOutline = ParseBool(val);
        else if (key == "esp.box_corner_length") d.boxCornerLength = ParseFloat(val, d.boxCornerLength);
        else if (key == "esp.box_visible_r") d.boxVisible[0] = ParseFloat(val, d.boxVisible[0]);
        else if (key == "esp.box_visible_g") d.boxVisible[1] = ParseFloat(val, d.boxVisible[1]);
        else if (key == "esp.box_visible_b") d.boxVisible[2] = ParseFloat(val, d.boxVisible[2]);
        else if (key == "esp.box_visible_a") d.boxVisible[3] = ParseFloat(val, d.boxVisible[3]);
        else if (key == "esp.box_occluded_r") d.boxOccluded[0] = ParseFloat(val, d.boxOccluded[0]);
        else if (key == "esp.box_occluded_g") d.boxOccluded[1] = ParseFloat(val, d.boxOccluded[1]);
        else if (key == "esp.box_occluded_b") d.boxOccluded[2] = ParseFloat(val, d.boxOccluded[2]);
        else if (key == "esp.box_occluded_a") d.boxOccluded[3] = ParseFloat(val, d.boxOccluded[3]);
        else if (key == "esp.box_fill_r") d.boxFillColor[0] = ParseFloat(val, d.boxFillColor[0]);
        else if (key == "esp.box_fill_g") d.boxFillColor[1] = ParseFloat(val, d.boxFillColor[1]);
        else if (key == "esp.box_fill_b") d.boxFillColor[2] = ParseFloat(val, d.boxFillColor[2]);
        else if (key == "esp.box_fill_a") d.boxFillColor[3] = ParseFloat(val, d.boxFillColor[3]);

        else if (key == "esp.health_enabled") d.healthEnabled = ParseBool(val);
        else if (key == "esp.health_position") d.healthPosition = ParseInt(val, d.healthPosition);
        else if (key == "esp.health_style") d.healthStyle = ParseInt(val, d.healthStyle);
        else if (key == "esp.health_color_r") d.healthColor[0] = ParseFloat(val, d.healthColor[0]);
        else if (key == "esp.health_color_g") d.healthColor[1] = ParseFloat(val, d.healthColor[1]);
        else if (key == "esp.health_color_b") d.healthColor[2] = ParseFloat(val, d.healthColor[2]);
        else if (key == "esp.health_color_a") d.healthColor[3] = ParseFloat(val, d.healthColor[3]);
        else if (key == "esp.health_low_r") d.healthLow[0] = ParseFloat(val, d.healthLow[0]);
        else if (key == "esp.health_low_g") d.healthLow[1] = ParseFloat(val, d.healthLow[1]);
        else if (key == "esp.health_low_b") d.healthLow[2] = ParseFloat(val, d.healthLow[2]);
        else if (key == "esp.health_low_a") d.healthLow[3] = ParseFloat(val, d.healthLow[3]);
        else if (key == "esp.health_high_r") d.healthHigh[0] = ParseFloat(val, d.healthHigh[0]);
        else if (key == "esp.health_high_g") d.healthHigh[1] = ParseFloat(val, d.healthHigh[1]);
        else if (key == "esp.health_high_b") d.healthHigh[2] = ParseFloat(val, d.healthHigh[2]);
        else if (key == "esp.health_high_a") d.healthHigh[3] = ParseFloat(val, d.healthHigh[3]);
        else if (key == "esp.health_show_value") d.healthShowValue = ParseBool(val);
        else if (key == "esp.health_thickness") d.healthThickness = ParseFloat(val, d.healthThickness);

        else if (key == "esp.ammo_enabled") d.ammoEnabled = ParseBool(val);
        else if (key == "esp.ammo_position") d.ammoPosition = ParseInt(val, d.ammoPosition);
        else if (key == "esp.ammo_color_r") d.ammoColor[0] = ParseFloat(val, d.ammoColor[0]);
        else if (key == "esp.ammo_color_g") d.ammoColor[1] = ParseFloat(val, d.ammoColor[1]);
        else if (key == "esp.ammo_color_b") d.ammoColor[2] = ParseFloat(val, d.ammoColor[2]);
        else if (key == "esp.ammo_color_a") d.ammoColor[3] = ParseFloat(val, d.ammoColor[3]);
        else if (key == "esp.ammo_show_value") d.ammoShowValue = ParseBool(val);
        else if (key == "esp.ammo_thickness") d.ammoThickness = ParseFloat(val, d.ammoThickness);

        else if (key == "esp.name_enabled") d.nameEnabled = ParseBool(val);
        else if (key == "esp.name_position") d.namePosition = ParseInt(val, d.namePosition);
        else if (key == "esp.name_color_r") d.nameColor[0] = ParseFloat(val, d.nameColor[0]);
        else if (key == "esp.name_color_g") d.nameColor[1] = ParseFloat(val, d.nameColor[1]);
        else if (key == "esp.name_color_b") d.nameColor[2] = ParseFloat(val, d.nameColor[2]);
        else if (key == "esp.name_color_a") d.nameColor[3] = ParseFloat(val, d.nameColor[3]);
        else if (key == "esp.name_occluded_r") d.nameOccluded[0] = ParseFloat(val, d.nameOccluded[0]);
        else if (key == "esp.name_occluded_g") d.nameOccluded[1] = ParseFloat(val, d.nameOccluded[1]);
        else if (key == "esp.name_occluded_b") d.nameOccluded[2] = ParseFloat(val, d.nameOccluded[2]);
        else if (key == "esp.name_occluded_a") d.nameOccluded[3] = ParseFloat(val, d.nameOccluded[3]);

        else if (key == "esp.skeleton_enabled") d.skeletonEnabled = ParseBool(val);
        else if (key == "esp.skeleton_color_r") d.skeletonColor[0] = ParseFloat(val, d.skeletonColor[0]);
        else if (key == "esp.skeleton_color_g") d.skeletonColor[1] = ParseFloat(val, d.skeletonColor[1]);
        else if (key == "esp.skeleton_color_b") d.skeletonColor[2] = ParseFloat(val, d.skeletonColor[2]);
        else if (key == "esp.skeleton_color_a") d.skeletonColor[3] = ParseFloat(val, d.skeletonColor[3]);
        else if (key == "esp.skeleton_occluded_r") d.skeletonOccluded[0] = ParseFloat(val, d.skeletonOccluded[0]);
        else if (key == "esp.skeleton_occluded_g") d.skeletonOccluded[1] = ParseFloat(val, d.skeletonOccluded[1]);
        else if (key == "esp.skeleton_occluded_b") d.skeletonOccluded[2] = ParseFloat(val, d.skeletonOccluded[2]);
        else if (key == "esp.skeleton_occluded_a") d.skeletonOccluded[3] = ParseFloat(val, d.skeletonOccluded[3]);
        else if (key == "esp.skeleton_thickness") d.skeletonThickness = ParseFloat(val, d.skeletonThickness);
        else if (key == "esp.skeleton_debug") d.skeletonDebug = ParseBool(val);

        else if (key == "esp.fov_circle_enabled") d.fovCircleEnabled = ParseBool(val);
        else if (key == "esp.fov_circle_color_r") d.fovCircleColor[0] = ParseFloat(val, d.fovCircleColor[0]);
        else if (key == "esp.fov_circle_color_g") d.fovCircleColor[1] = ParseFloat(val, d.fovCircleColor[1]);
        else if (key == "esp.fov_circle_color_b") d.fovCircleColor[2] = ParseFloat(val, d.fovCircleColor[2]);
        else if (key == "esp.fov_circle_color_a") d.fovCircleColor[3] = ParseFloat(val, d.fovCircleColor[3]);

        else if (key == "esp.weapon_enabled") d.weaponEnabled = ParseBool(val);
        else if (key == "esp.weapon_color_r") d.weaponColor[0] = ParseFloat(val, d.weaponColor[0]);
        else if (key == "esp.weapon_color_g") d.weaponColor[1] = ParseFloat(val, d.weaponColor[1]);
        else if (key == "esp.weapon_color_b") d.weaponColor[2] = ParseFloat(val, d.weaponColor[2]);
        else if (key == "esp.weapon_color_a") d.weaponColor[3] = ParseFloat(val, d.weaponColor[3]);
        else if (key == "esp.weapon_occluded_r") d.weaponOccluded[0] = ParseFloat(val, d.weaponOccluded[0]);
        else if (key == "esp.weapon_occluded_g") d.weaponOccluded[1] = ParseFloat(val, d.weaponOccluded[1]);
        else if (key == "esp.weapon_occluded_b") d.weaponOccluded[2] = ParseFloat(val, d.weaponOccluded[2]);
        else if (key == "esp.weapon_occluded_a") d.weaponOccluded[3] = ParseFloat(val, d.weaponOccluded[3]);

        else if (key == "esp.flags_enabled") d.flagsEnabled = ParseBool(val);
        else if (key == "esp.flags") d.flags = ParseInt(val, d.flags);

        else if (key == "esp.oof_enabled") d.oofEnabled = ParseBool(val);
        else if (key == "esp.oof_radius_x") d.oofRadiusX = ParseFloat(val, d.oofRadiusX);
        else if (key == "esp.oof_radius_y") d.oofRadiusY = ParseFloat(val, d.oofRadiusY);
        else if (key == "esp.oof_width") d.oofWidth = ParseFloat(val, d.oofWidth);
        else if (key == "esp.oof_height") d.oofHeight = ParseFloat(val, d.oofHeight);
        else if (key == "esp.oof_visible_r") d.oofVisible[0] = ParseFloat(val, d.oofVisible[0]);
        else if (key == "esp.oof_visible_g") d.oofVisible[1] = ParseFloat(val, d.oofVisible[1]);
        else if (key == "esp.oof_visible_b") d.oofVisible[2] = ParseFloat(val, d.oofVisible[2]);
        else if (key == "esp.oof_visible_a") d.oofVisible[3] = ParseFloat(val, d.oofVisible[3]);
        else if (key == "esp.oof_occluded_r") d.oofOccluded[0] = ParseFloat(val, d.oofOccluded[0]);
        else if (key == "esp.oof_occluded_g") d.oofOccluded[1] = ParseFloat(val, d.oofOccluded[1]);
        else if (key == "esp.oof_occluded_b") d.oofOccluded[2] = ParseFloat(val, d.oofOccluded[2]);
        else if (key == "esp.oof_occluded_a") d.oofOccluded[3] = ParseFloat(val, d.oofOccluded[3]);

        else if (key == "esp.item_overlay_enabled") d.itemOverlayEnabled = ParseBool(val);
        else if (key == "esp.item_overlay_text") d.itemOverlayText = ParseBool(val);
        else if (key == "esp.item_overlay_distance") d.itemOverlayDistance = ParseBool(val);
        else if (key == "esp.item_overlay_max_distance") d.itemOverlayMaxDistance = ParseFloat(val, d.itemOverlayMaxDistance);
        else if (key == "esp.item_overlay_color_r") d.itemOverlayColor[0] = ParseFloat(val, d.itemOverlayColor[0]);
        else if (key == "esp.item_overlay_color_g") d.itemOverlayColor[1] = ParseFloat(val, d.itemOverlayColor[1]);
        else if (key == "esp.item_overlay_color_b") d.itemOverlayColor[2] = ParseFloat(val, d.itemOverlayColor[2]);
        else if (key == "esp.item_overlay_color_a") d.itemOverlayColor[3] = ParseFloat(val, d.itemOverlayColor[3]);

        else if (key == "esp.spectator_list_enabled") d.spectatorListEnabled = ParseBool(val);
        else if (key == "esp.radar_enabled") d.radarEnabled = ParseBool(val);
        else if (key == "esp.spectator_list_color_r") d.spectatorListColor[0] = ParseFloat(val, d.spectatorListColor[0]);
        else if (key == "esp.spectator_list_color_g") d.spectatorListColor[1] = ParseFloat(val, d.spectatorListColor[1]);
        else if (key == "esp.spectator_list_color_b") d.spectatorListColor[2] = ParseFloat(val, d.spectatorListColor[2]);
        else if (key == "esp.spectator_list_color_a") d.spectatorListColor[3] = ParseFloat(val, d.spectatorListColor[3]);
        else if (key == "esp.spectator_list_x") d.spectatorListX = ParseFloat(val, d.spectatorListX);
        else if (key == "esp.spectator_list_y") d.spectatorListY = ParseFloat(val, d.spectatorListY);
        else return false;

        return true;
    }

    static bool ParseCombatKey(const std::string& key, const std::string& val, MiscData& d) {
        if (key == "combat.min_damage_pistol") d.combatMinDamage[0] = ParseFloat(val, d.combatMinDamage[0]);
        else if (key == "combat.min_damage_smg") d.combatMinDamage[1] = ParseFloat(val, d.combatMinDamage[1]);
        else if (key == "combat.min_damage_rifle") d.combatMinDamage[2] = ParseFloat(val, d.combatMinDamage[2]);
        else if (key == "combat.min_damage_shotgun") d.combatMinDamage[3] = ParseFloat(val, d.combatMinDamage[3]);
        else if (key == "combat.min_damage_sniper") d.combatMinDamage[4] = ParseFloat(val, d.combatMinDamage[4]);
        else if (key == "combat.min_damage_other") d.combatMinDamage[5] = ParseFloat(val, d.combatMinDamage[5]);

        else if (key == "combat.hitchance_pistol") d.combatHitchance[0] = ParseFloat(val, d.combatHitchance[0]);
        else if (key == "combat.hitchance_smg") d.combatHitchance[1] = ParseFloat(val, d.combatHitchance[1]);
        else if (key == "combat.hitchance_rifle") d.combatHitchance[2] = ParseFloat(val, d.combatHitchance[2]);
        else if (key == "combat.hitchance_shotgun") d.combatHitchance[3] = ParseFloat(val, d.combatHitchance[3]);
        else if (key == "combat.hitchance_sniper") d.combatHitchance[4] = ParseFloat(val, d.combatHitchance[4]);
        else if (key == "combat.hitchance_other") d.combatHitchance[5] = ParseFloat(val, d.combatHitchance[5]);

        else if (key == "combat.fov_pistol") d.combatFov[0] = ParseFloat(val, d.combatFov[0]);
        else if (key == "combat.fov_smg") d.combatFov[1] = ParseFloat(val, d.combatFov[1]);
        else if (key == "combat.fov_rifle") d.combatFov[2] = ParseFloat(val, d.combatFov[2]);
        else if (key == "combat.fov_shotgun") d.combatFov[3] = ParseFloat(val, d.combatFov[3]);
        else if (key == "combat.fov_sniper") d.combatFov[4] = ParseFloat(val, d.combatFov[4]);
        else if (key == "combat.fov_other") d.combatFov[5] = ParseFloat(val, d.combatFov[5]);

        else if (key == "combat.enabled") d.combatEnabled = ParseBool(val);
        else if (key == "combat.shot_delay") d.combatShotDelay = ParseInt(val, d.combatShotDelay);
        else if (key == "combat.smoothing") d.combatSmoothing = ParseInt(val, d.combatSmoothing);
        else if (key == "combat.reaction_time") d.combatReactionTime = ParseInt(val, d.combatReactionTime);
        else if (key == "combat.hitboxes") d.combatHitboxes = (uint32_t)ParseInt(val, (int)d.combatHitboxes);
        else if (key == "combat.autofire") d.combatAutoFire = ParseBool(val);
        else if (key == "combat.autoscope") d.combatAutoScope = ParseBool(val);
        else if (key == "combat.autostop") d.combatAutoStop = ParseBool(val);
        else if (key == "combat.autowall") d.combatAutoWall = ParseBool(val);

        else if (key == "crosshair.penetration_enabled") d.penCrosshairEnabled = ParseBool(val);
        else if (key == "crosshair.opacity") d.penCrosshairOpacity = ParseFloat(val, d.penCrosshairOpacity);
        else if (key == "crosshair.penetrable_r") d.penCrosshairPenetrable[0] = ParseFloat(val, d.penCrosshairPenetrable[0]);
        else if (key == "crosshair.penetrable_g") d.penCrosshairPenetrable[1] = ParseFloat(val, d.penCrosshairPenetrable[1]);
        else if (key == "crosshair.penetrable_b") d.penCrosshairPenetrable[2] = ParseFloat(val, d.penCrosshairPenetrable[2]);
        else if (key == "crosshair.penetrable_a") d.penCrosshairPenetrable[3] = ParseFloat(val, d.penCrosshairPenetrable[3]);
        else if (key == "crosshair.blocked_r") d.penCrosshairBlocked[0] = ParseFloat(val, d.penCrosshairBlocked[0]);
        else if (key == "crosshair.blocked_g") d.penCrosshairBlocked[1] = ParseFloat(val, d.penCrosshairBlocked[1]);
        else if (key == "crosshair.blocked_b") d.penCrosshairBlocked[2] = ParseFloat(val, d.penCrosshairBlocked[2]);
        else if (key == "crosshair.blocked_a") d.penCrosshairBlocked[3] = ParseFloat(val, d.penCrosshairBlocked[3]);
        else return false;

        return true;
    }

    static bool ParseMiscKey(const std::string& key, const std::string& val, MiscData& d) {
        if (ParseCombatKey(key, val, d)) return true;

        if (key == "removals.flash") d.removalsFlash = ParseBool(val);
        else if (key == "removals.smoke") d.removalsSmoke = ParseBool(val);

        else if (key == "bombtimer.enabled") d.bombTimerEnabled = ParseBool(val);
        else if (key == "bombtimer.hud") d.bombTimerHud = ParseBool(val);
        else if (key == "bombtimer.defuse") d.bombTimerDefuse = ParseBool(val);
        else if (key == "bombtimer.site") d.bombTimerSite = ParseBool(val);
        else if (key == "bombtimer.scale") d.bombTimerScale = ParseFloat(val, d.bombTimerScale);
        else if (key == "bombtimer.color_r") d.bombTimerColor[0] = ParseFloat(val, d.bombTimerColor[0]);
        else if (key == "bombtimer.color_g") d.bombTimerColor[1] = ParseFloat(val, d.bombTimerColor[1]);
        else if (key == "bombtimer.color_b") d.bombTimerColor[2] = ParseFloat(val, d.bombTimerColor[2]);
        else if (key == "bombtimer.color_a") d.bombTimerColor[3] = ParseFloat(val, d.bombTimerColor[3]);
        else if (key == "bombtimer.defuse_color_r") d.bombTimerDefuseColor[0] = ParseFloat(val, d.bombTimerDefuseColor[0]);
        else if (key == "bombtimer.defuse_color_g") d.bombTimerDefuseColor[1] = ParseFloat(val, d.bombTimerDefuseColor[1]);
        else if (key == "bombtimer.defuse_color_b") d.bombTimerDefuseColor[2] = ParseFloat(val, d.bombTimerDefuseColor[2]);
        else if (key == "bombtimer.defuse_color_a") d.bombTimerDefuseColor[3] = ParseFloat(val, d.bombTimerDefuseColor[3]);

        else if (key == "world.skybox_enabled") d.skyboxEnabled = ParseBool(val);
        else if (key == "world.skybox_index") d.skyboxIndex = ParseInt(val, d.skyboxIndex);

        else if (key == "world.fog_enabled") d.fogEnabled = ParseBool(val);
        else if (key == "world.fog_density") d.fogDensity = ParseFloat(val, d.fogDensity);
        else if (key == "world.fog_anisotropy") d.fogAnisotropy = ParseFloat(val, d.fogAnisotropy);
        else if (key == "world.fog_draw_distance") d.fogDrawDistance = ParseFloat(val, d.fogDrawDistance);
        else if (key == "world.fog_color_r") d.fogColor[0] = ParseFloat(val, d.fogColor[0]);
        else if (key == "world.fog_color_g") d.fogColor[1] = ParseFloat(val, d.fogColor[1]);
        else if (key == "world.fog_color_b") d.fogColor[2] = ParseFloat(val, d.fogColor[2]);
        else if (key == "world.fog_color_a") d.fogColor[3] = ParseFloat(val, d.fogColor[3]);

        else if (key == "world.bloom_enabled") d.bloomEnabled = ParseBool(val);
        else if (key == "world.bloom_value") d.bloomValue = ParseFloat(val, d.bloomValue);

        else if (key == "world.gamma_enabled") d.gammaEnabled = ParseBool(val);
        else if (key == "world.gamma_value") d.gammaValue = ParseFloat(val, d.gammaValue);

        else if (key == "world.dof_enabled") d.dofEnabled = ParseBool(val);
        else if (key == "world.dof_near_blurry") d.dofNearBlurry = ParseFloat(val, d.dofNearBlurry);
        else if (key == "world.dof_near_crisp") d.dofNearCrisp = ParseFloat(val, d.dofNearCrisp);
        else if (key == "world.dof_far_crisp") d.dofFarCrisp = ParseFloat(val, d.dofFarCrisp);
        else if (key == "world.dof_far_blurry") d.dofFarBlurry = ParseFloat(val, d.dofFarBlurry);

        else if (key == "world.wetness_enabled") d.wetnessEnabled = ParseBool(val);
        else if (key == "world.wetness_density") d.wetnessDensity = ParseFloat(val, d.wetnessDensity);
        else if (key == "world.wetness_speed") d.wetnessSpeed = ParseFloat(val, d.wetnessSpeed);

        else if (key == "world.wind_enabled") d.windEnabled = ParseBool(val);
        else if (key == "world.wind_strength") d.windStrength = ParseFloat(val, d.windStrength);
        else if (key == "world.wind_direction") d.windDirection = ParseFloat(val, d.windDirection);
        else if (key == "world.wind_turbulence") d.windTurbulence = ParseFloat(val, d.windTurbulence);

        else if (key == "world.weather_enabled") d.weatherEnabled = ParseBool(val);
        else if (key == "world.weather_type") d.weatherType = ParseInt(val, d.weatherType);
        else if (key == "world.weather_color_r") d.weatherColor[0] = ParseFloat(val, d.weatherColor[0]);
        else if (key == "world.weather_color_g") d.weatherColor[1] = ParseFloat(val, d.weatherColor[1]);
        else if (key == "world.weather_color_b") d.weatherColor[2] = ParseFloat(val, d.weatherColor[2]);
        else if (key == "world.weather_color_a") d.weatherColor[3] = ParseFloat(val, d.weatherColor[3]);

        else if (key == "world.tracer_enabled") d.tracerEnabled = ParseBool(val);
        else if (key == "world.tracer_color_r") d.tracerColor[0] = ParseFloat(val, d.tracerColor[0]);
        else if (key == "world.tracer_color_g") d.tracerColor[1] = ParseFloat(val, d.tracerColor[1]);
        else if (key == "world.tracer_color_b") d.tracerColor[2] = ParseFloat(val, d.tracerColor[2]);
        else if (key == "world.tracer_color_a") d.tracerColor[3] = ParseFloat(val, d.tracerColor[3]);
        else if (key == "world.tracer_duration") d.tracerDuration = ParseFloat(val, d.tracerDuration);

        else if (key == "world.death_effect_enabled") d.deathEffectEnabled = ParseBool(val);
        else if (key == "world.death_effect_color_r") d.deathEffectColor[0] = ParseFloat(val, d.deathEffectColor[0]);
        else if (key == "world.death_effect_color_g") d.deathEffectColor[1] = ParseFloat(val, d.deathEffectColor[1]);
        else if (key == "world.death_effect_color_b") d.deathEffectColor[2] = ParseFloat(val, d.deathEffectColor[2]);
        else if (key == "world.death_effect_color_a") d.deathEffectColor[3] = ParseFloat(val, d.deathEffectColor[3]);

        else if (key == "spotify.enabled") d.spotifyEnabled = ParseBool(val);
        else if (key == "spotify.accent_r") d.spotifyAccent[0] = ParseFloat(val, d.spotifyAccent[0]);
        else if (key == "spotify.accent_g") d.spotifyAccent[1] = ParseFloat(val, d.spotifyAccent[1]);
        else if (key == "spotify.accent_b") d.spotifyAccent[2] = ParseFloat(val, d.spotifyAccent[2]);
        else if (key == "spotify.accent_a") d.spotifyAccent[3] = ParseFloat(val, d.spotifyAccent[3]);
        else if (key == "spotify.x") d.spotifyX = ParseFloat(val, d.spotifyX);
        else if (key == "spotify.y") d.spotifyY = ParseFloat(val, d.spotifyY);
        else if (key == "spotify.background") d.spotifyBackground = ParseFloat(val, d.spotifyBackground);
        else if (key == "spotify.radius") d.spotifyRadius = ParseFloat(val, d.spotifyRadius);
        else if (key == "spotify.progress") d.spotifyProgress = ParseBool(val);
        else if (key == "spotify.time") d.spotifyTime = ParseBool(val);
        else if (key == "spotify.artist") d.spotifyArtist = ParseBool(val);

        else if (key == "grenade.enabled") d.grenadeEnabled = ParseBool(val);
        else if (key == "grenade.bounces") d.grenadeBounces = ParseBool(val);
        else if (key == "grenade.landing") d.grenadeLanding = ParseBool(val);
        else if (key == "grenade.aura") d.grenadeAura = ParseBool(val);
        else if (key == "grenade.color_r") d.grenadeColor[0] = ParseFloat(val, d.grenadeColor[0]);
        else if (key == "grenade.color_g") d.grenadeColor[1] = ParseFloat(val, d.grenadeColor[1]);
        else if (key == "grenade.color_b") d.grenadeColor[2] = ParseFloat(val, d.grenadeColor[2]);
        else if (key == "grenade.color_a") d.grenadeColor[3] = ParseFloat(val, d.grenadeColor[3]);
        else if (key == "grenade.smoke_color_r") d.grenadeSmokeColor[0] = ParseFloat(val, d.grenadeSmokeColor[0]);
        else if (key == "grenade.smoke_color_g") d.grenadeSmokeColor[1] = ParseFloat(val, d.grenadeSmokeColor[1]);
        else if (key == "grenade.smoke_color_b") d.grenadeSmokeColor[2] = ParseFloat(val, d.grenadeSmokeColor[2]);
        else if (key == "grenade.smoke_color_a") d.grenadeSmokeColor[3] = ParseFloat(val, d.grenadeSmokeColor[3]);
        else if (key == "grenade.fire_color_r") d.grenadeFireColor[0] = ParseFloat(val, d.grenadeFireColor[0]);
        else if (key == "grenade.fire_color_g") d.grenadeFireColor[1] = ParseFloat(val, d.grenadeFireColor[1]);
        else if (key == "grenade.fire_color_b") d.grenadeFireColor[2] = ParseFloat(val, d.grenadeFireColor[2]);
        else if (key == "grenade.fire_color_a") d.grenadeFireColor[3] = ParseFloat(val, d.grenadeFireColor[3]);
        else if (key == "grenade.thickness") d.grenadeThickness = ParseFloat(val, d.grenadeThickness);

        else if (key == "thirdperson.enabled") d.thirdPersonEnabled = ParseBool(val);
        else if (key == "thirdperson.key") d.thirdPersonKey = ParseInt(val, d.thirdPersonKey);
        else if (key == "thirdperson.distance") d.thirdPersonDistance = ParseFloat(val, d.thirdPersonDistance);

        else if (key == "trigger.enabled") d.triggerEnabled = ParseBool(val);
        else if (key == "trigger.key") d.triggerKey = ParseInt(val, d.triggerKey);
        else if (key == "trigger.team_check") d.triggerTeamCheck = ParseBool(val);
        else if (key == "trigger.hitboxes") d.triggerHitboxes = (uint32_t)ParseInt(val, (int)d.triggerHitboxes);
        else if (key == "trigger.delay") d.triggerDelay = ParseInt(val, d.triggerDelay);
        else if (key == "trigger.seed_trigger") d.triggerSeedTrigger = ParseBool(val);

        else if (key == "aim.enabled") d.aimEnabled = ParseBool(val);
        else if (key == "aim.key") d.aimKey = ParseInt(val, d.aimKey);
        else if (key == "aim.team_check") d.aimTeamCheck = ParseBool(val);
        else if (key == "aim.hitboxes") d.aimHitboxes = (uint32_t)ParseInt(val, (int)d.aimHitboxes);
        else if (key == "aim.fov") d.aimFov = ParseFloat(val, d.aimFov);
        else if (key == "aim.smooth") d.aimSmooth = ParseInt(val, d.aimSmooth);
        else if (key == "aim.multipoint") d.aimMultiPoint = ParseBool(val);
        else if (key == "aim.multipoint_scale") d.aimMultiPointScale = ParseFloat(val, d.aimMultiPointScale);
        else if (key == "aim.humanize") d.aimHumanize = ParseBool(val);
        else if (key == "aim.humanize_amount") d.aimHumanizeAmount = ParseFloat(val, d.aimHumanizeAmount);
        else if (key == "aim.priority") d.aimPriority = ParseInt(val, d.aimPriority);

        else if (key == "rcs.enabled") d.rcsEnabled = ParseBool(val);
        else if (key == "rcs.pitch") d.rcsPitch = ParseFloat(val, d.rcsPitch);
        else if (key == "rcs.yaw") d.rcsYaw = ParseFloat(val, d.rcsYaw);
        else if (key == "rcs.start_bullet") d.rcsStartBullet = ParseInt(val, d.rcsStartBullet);
        else if (key == "rcs.dampening") d.rcsDampening = ParseFloat(val, d.rcsDampening);

        else if (key == "menu.key") d.menuKey = ParseInt(val, d.menuKey);
        else if (key == "menu.unload_key") d.unloadKey = ParseInt(val, d.unloadKey);
        else if (key == "menu.accent_r") d.accent[0] = ParseFloat(val, d.accent[0]);
        else if (key == "menu.accent_g") d.accent[1] = ParseFloat(val, d.accent[1]);
        else if (key == "menu.accent_b") d.accent[2] = ParseFloat(val, d.accent[2]);
        else return false;

        return true;
    }

    static bool ParseHelperKey(const std::string& key, const std::string& val, HelperData& d) {
        if (key == "helper.enabled") d.enabled = ParseBool(val);
        else if (key == "helper.visible") d.visible = ParseBool(val);
        else if (key == "helper.radius") d.radius = ParseFloat(val, d.radius);
        else if (key == "helper.thickness") d.thickness = ParseFloat(val, d.thickness);
        else if (key == "helper.text_size") d.textSize = ParseFloat(val, d.textSize);
        else if (key == "helper.add_key") d.addKey = ParseInt(val, d.addKey);
        else if (key == "helper.delete_key") d.deleteKey = ParseInt(val, d.deleteKey);
        else if (key == "helper.filter_smoke") d.filter[0] = ParseBool(val);
        else if (key == "helper.filter_molotov") d.filter[1] = ParseBool(val);
        else if (key == "helper.filter_frag") d.filter[2] = ParseBool(val);
        else if (key == "helper.filter_flash") d.filter[3] = ParseBool(val);
        else if (key == "helper.circle_color_r") d.circleColor[0] = ParseFloat(val, d.circleColor[0]);
        else if (key == "helper.circle_color_g") d.circleColor[1] = ParseFloat(val, d.circleColor[1]);
        else if (key == "helper.circle_color_b") d.circleColor[2] = ParseFloat(val, d.circleColor[2]);
        else if (key == "helper.circle_color_a") d.circleColor[3] = ParseFloat(val, d.circleColor[3]);
        else if (key == "helper.active_color_r") d.activeColor[0] = ParseFloat(val, d.activeColor[0]);
        else if (key == "helper.active_color_g") d.activeColor[1] = ParseFloat(val, d.activeColor[1]);
        else if (key == "helper.active_color_b") d.activeColor[2] = ParseFloat(val, d.activeColor[2]);
        else if (key == "helper.active_color_a") d.activeColor[3] = ParseFloat(val, d.activeColor[3]);
        else if (key == "helper.line_color_r") d.lineColor[0] = ParseFloat(val, d.lineColor[0]);
        else if (key == "helper.line_color_g") d.lineColor[1] = ParseFloat(val, d.lineColor[1]);
        else if (key == "helper.line_color_b") d.lineColor[2] = ParseFloat(val, d.lineColor[2]);
        else if (key == "helper.line_color_a") d.lineColor[3] = ParseFloat(val, d.lineColor[3]);
        else if (key == "helper.text_color_r") d.textColor[0] = ParseFloat(val, d.textColor[0]);
        else if (key == "helper.text_color_g") d.textColor[1] = ParseFloat(val, d.textColor[1]);
        else if (key == "helper.text_color_b") d.textColor[2] = ParseFloat(val, d.textColor[2]);
        else if (key == "helper.text_color_a") d.textColor[3] = ParseFloat(val, d.textColor[3]);
        else return false;

        return true;
    }

    static bool ParseMovementKey(const std::string& key, const std::string& val, MovementData& d) {
        if (key == "movement.bhop") d.bhop = ParseBool(val);
        else if (key == "movement.quick_peek") d.quickPeek = ParseBool(val);
        else if (key == "movement.quick_peek_mode") d.quickPeekMode = ParseInt(val, d.quickPeekMode);
        else if (key == "movement.quick_peek_key") d.quickPeekKey = ParseInt(val, d.quickPeekKey);
        else if (key == "movement.quick_peek_color_r") d.quickPeekColor[0] = ParseFloat(val, d.quickPeekColor[0]);
        else if (key == "movement.quick_peek_color_g") d.quickPeekColor[1] = ParseFloat(val, d.quickPeekColor[1]);
        else if (key == "movement.quick_peek_color_b") d.quickPeekColor[2] = ParseFloat(val, d.quickPeekColor[2]);
        else if (key == "movement.quick_peek_color_a") d.quickPeekColor[3] = ParseFloat(val, d.quickPeekColor[3]);
        else return false;

        return true;
    }

    static SkinEntryData* FindSkinEntry(SkinsData& d, int defIndex, int team) {
        for (auto& e : d.entries) {
            if (e.defIndex == defIndex && e.team == team) return &e;
        }

        SkinEntryData entry;
        entry.defIndex = defIndex;
        entry.team = team;
        d.entries.push_back(entry);
        return &d.entries.back();
    }

    static bool ParseSkinsKey(const std::string& key, const std::string& val, SkinsData& d) {
        if (key.rfind("skins.", 0) != 0) return false;

        const size_t nameStart = 6;
        const size_t dot = key.find('.', nameStart);
        if (dot == std::string::npos) return false;

        const int defIndex = ParseInt(key.substr(nameStart, dot - nameStart), 0);
        if (defIndex <= 0) return false;

        std::string field = key.substr(dot + 1);
        int team = 0;
        if (field.rfind("t.", 0) == 0) {
            team = 2;
            field = field.substr(2);
        }
        else if (field.rfind("ct.", 0) == 0) {
            team = 3;
            field = field.substr(3);
        }

        SkinEntryData* entry = FindSkinEntry(d, defIndex, team);

        if (field == "kit") entry->kit = ParseInt(val, entry->kit);
        else if (field == "wear") entry->wear = ParseFloat(val, entry->wear);
        else if (field == "seed") entry->seed = ParseInt(val, entry->seed);
        else if (field == "model") entry->model = ParseInt(val, entry->model);
        else return false;

        return true;
    }

    static GlovesEntryData* FindGlovesEntry(GlovesData& d, int team) {
        for (auto& e : d.entries) {
            if (e.team == team) return &e;
        }

        GlovesEntryData entry;
        entry.team = team;
        d.entries.push_back(entry);
        return &d.entries.back();
    }

    static bool ParseGlovesKey(const std::string& key, const std::string& val, GlovesData& d) {
        if (key.rfind("gloves.", 0) != 0) return false;

        int team = 0;
        size_t fieldStart = 0;
        if (key.rfind("gloves.t.", 0) == 0) {
            team = 2;
            fieldStart = 9;
        }
        else if (key.rfind("gloves.ct.", 0) == 0) {
            team = 3;
            fieldStart = 10;
        }
        else {
            return false;
        }

        const std::string field = key.substr(fieldStart);
        GlovesEntryData* entry = FindGlovesEntry(d, team);

        if (field == "model") entry->model = ParseInt(val, entry->model);
        else if (field == "kit") entry->kit = ParseInt(val, entry->kit);
        else if (field == "wear") entry->wear = ParseFloat(val, entry->wear);
        else if (field == "seed") entry->seed = ParseInt(val, entry->seed);
        else return false;

        return true;
    }

    static bool ParseAgentsKey(const std::string& key, const std::string& val, AgentsData& d) {
        if (key == "agents.t.def") {
            d.defT = ParseInt(val, d.defT);
            return true;
        }
        if (key == "agents.ct.def") {
            d.defCT = ParseInt(val, d.defCT);
            return true;
        }
        return false;
    }

    bool Initialize() {
        const std::string docs = GetDocumentsPath();
        g_directory = docs + "\\lavender\\configs";

        std::error_code ec;
        std::filesystem::create_directories(g_directory, ec);

        return true;
    }

    void Shutdown() {}

    bool Exists(const std::string& name) {
        if (name.empty()) return false;
        std::error_code ec;
        return std::filesystem::exists(PathFor(name), ec);
    }

    std::vector<std::string> List() {
        std::vector<std::string> out;
        std::error_code ec;
        if (!std::filesystem::exists(g_directory, ec)) return out;
        for (const auto& entry : std::filesystem::directory_iterator(g_directory, ec)) {
            if (ec) break;
            if (!entry.is_regular_file(ec)) continue;
            if (entry.path().extension() != ".lav") continue;
            out.push_back(entry.path().stem().string());
        }
        std::sort(out.begin(), out.end());
        return out;
    }

    bool Save(const std::string& name) {
        if (name.empty()) return false;

        std::ofstream f(PathFor(name), std::ios::trunc);
        if (!f.is_open()) return false;

        static const char* kChamsTargetKeys[] = {
            "enemy", "team", "local", "local_weapon", "enemy_ragdoll", "team_ragdoll", "local_ragdoll",
            "item_pistol", "item_smg", "item_rifle", "item_shotgun", "item_sniper", "item_other"
        };
        static const char* kChamsLayerKeys[] = { "primary", "secondary", "overlay" };

        for (int t = 0; t < (int)Chams::Target::Count; ++t) {
            const Chams::Target target = (Chams::Target)t;
            const std::string prefix = std::string("chams.") + kChamsTargetKeys[t] + ".";
            f << prefix << "enabled=" << (Chams::IsTargetEnabled(target) ? 1 : 0) << "\n";

            for (int l = 0; l < (int)Chams::Layer::Count; ++l) {
                const Chams::Layer layer = (Chams::Layer)l;
                const std::string layerPrefix = prefix + kChamsLayerKeys[l] + ".";
                f << layerPrefix << "enabled=" << (Chams::IsLayerEnabled(target, layer) ? 1 : 0) << "\n";
                f << layerPrefix << "material=" << Chams::GetLayerMaterial(target, layer) << "\n";
                f << layerPrefix << "occluded=" << (Chams::IsLayerOccluded(target, layer) ? 1 : 0) << "\n";
                const float* cc = Chams::GetLayerColor(target, layer);
                f << layerPrefix << "color_r=" << cc[0] << "\n";
                f << layerPrefix << "color_g=" << cc[1] << "\n";
                f << layerPrefix << "color_b=" << cc[2] << "\n";
                f << layerPrefix << "color_a=" << cc[3] << "\n";
            }
        }

        static const char* kGlowTargetKeys[] = {
            "enemy", "team", "local", "enemy_ragdoll", "team_ragdoll", "local_ragdoll",
            "item_pistol", "item_smg", "item_rifle", "item_shotgun", "item_sniper", "item_other"
        };

        for (int t = 0; t < (int)Glow::Target::Count; ++t) {
            const Glow::Target target = (Glow::Target)t;
            const std::string prefix = std::string("glow.") + kGlowTargetKeys[t] + ".";
            f << prefix << "enabled=" << (Glow::IsEnabled(target) ? 1 : 0) << "\n";
            const float* gc = Glow::GetColor(target);
            f << prefix << "color_r=" << gc[0] << "\n";
            f << prefix << "color_g=" << gc[1] << "\n";
            f << prefix << "color_b=" << gc[2] << "\n";
            f << prefix << "color_a=" << gc[3] << "\n";
        }

        f << "esp.enabled=" << (Esp::IsEnabled() ? 1 : 0) << "\n";
        f << "esp.team_check=" << (Esp::IsTeamCheck() ? 1 : 0) << "\n";
        f << "esp.box_enabled=" << (Esp::IsBoxEnabled() ? 1 : 0) << "\n";
        f << "esp.box_style=" << Esp::GetBoxStyle() << "\n";
        f << "esp.box_fill=" << (Esp::IsBoxFillEnabled() ? 1 : 0) << "\n";
        f << "esp.box_outline=" << (Esp::IsBoxOutlineEnabled() ? 1 : 0) << "\n";
        f << "esp.box_corner_length=" << Esp::GetBoxCornerLength() << "\n";
        const float* vc = Esp::GetBoxVisibleColor();
        f << "esp.box_visible_r=" << vc[0] << "\n";
        f << "esp.box_visible_g=" << vc[1] << "\n";
        f << "esp.box_visible_b=" << vc[2] << "\n";
        f << "esp.box_visible_a=" << vc[3] << "\n";
        const float* oc = Esp::GetBoxOccludedColor();
        f << "esp.box_occluded_r=" << oc[0] << "\n";
        f << "esp.box_occluded_g=" << oc[1] << "\n";
        f << "esp.box_occluded_b=" << oc[2] << "\n";
        f << "esp.box_occluded_a=" << oc[3] << "\n";
        const float* fc = Esp::GetBoxFillColor();
        f << "esp.box_fill_r=" << fc[0] << "\n";
        f << "esp.box_fill_g=" << fc[1] << "\n";
        f << "esp.box_fill_b=" << fc[2] << "\n";
        f << "esp.box_fill_a=" << fc[3] << "\n";

        f << "esp.health_enabled=" << (Esp::IsHealthEnabled() ? 1 : 0) << "\n";
        f << "esp.health_position=" << Esp::GetHealthPosition() << "\n";
        f << "esp.health_style=" << Esp::GetHealthStyle() << "\n";
        const float* hc = Esp::GetHealthColor();
        f << "esp.health_color_r=" << hc[0] << "\n";
        f << "esp.health_color_g=" << hc[1] << "\n";
        f << "esp.health_color_b=" << hc[2] << "\n";
        f << "esp.health_color_a=" << hc[3] << "\n";
        const float* hl = Esp::GetHealthLowColor();
        f << "esp.health_low_r=" << hl[0] << "\n";
        f << "esp.health_low_g=" << hl[1] << "\n";
        f << "esp.health_low_b=" << hl[2] << "\n";
        f << "esp.health_low_a=" << hl[3] << "\n";
        const float* hh = Esp::GetHealthHighColor();
        f << "esp.health_high_r=" << hh[0] << "\n";
        f << "esp.health_high_g=" << hh[1] << "\n";
        f << "esp.health_high_b=" << hh[2] << "\n";
        f << "esp.health_high_a=" << hh[3] << "\n";
        f << "esp.health_show_value=" << (Esp::IsHealthShowValue() ? 1 : 0) << "\n";
        f << "esp.health_thickness=" << Esp::GetHealthThickness() << "\n";

        f << "esp.ammo_enabled=" << (Esp::IsAmmoEnabled() ? 1 : 0) << "\n";
        f << "esp.ammo_position=" << Esp::GetAmmoPosition() << "\n";
        const float* ac = Esp::GetAmmoColor();
        f << "esp.ammo_color_r=" << ac[0] << "\n";
        f << "esp.ammo_color_g=" << ac[1] << "\n";
        f << "esp.ammo_color_b=" << ac[2] << "\n";
        f << "esp.ammo_color_a=" << ac[3] << "\n";
        f << "esp.ammo_show_value=" << (Esp::IsAmmoShowValue() ? 1 : 0) << "\n";
        f << "esp.ammo_thickness=" << Esp::GetAmmoThickness() << "\n";

        f << "esp.name_enabled=" << (Esp::IsNameEnabled() ? 1 : 0) << "\n";
        f << "esp.name_position=" << Esp::GetNamePosition() << "\n";
        const float* nc = Esp::GetNameColor();
        f << "esp.name_color_r=" << nc[0] << "\n";
        f << "esp.name_color_g=" << nc[1] << "\n";
        f << "esp.name_color_b=" << nc[2] << "\n";
        f << "esp.name_color_a=" << nc[3] << "\n";
        const float* noc = Esp::GetNameOccludedColor();
        f << "esp.name_occluded_r=" << noc[0] << "\n";
        f << "esp.name_occluded_g=" << noc[1] << "\n";
        f << "esp.name_occluded_b=" << noc[2] << "\n";
        f << "esp.name_occluded_a=" << noc[3] << "\n";

        f << "esp.skeleton_enabled=" << (Esp::IsSkeletonEnabled() ? 1 : 0) << "\n";
        const float* sc = Esp::GetSkeletonColor();
        f << "esp.skeleton_color_r=" << sc[0] << "\n";
        f << "esp.skeleton_color_g=" << sc[1] << "\n";
        f << "esp.skeleton_color_b=" << sc[2] << "\n";
        f << "esp.skeleton_color_a=" << sc[3] << "\n";
        const float* soc = Esp::GetSkeletonOccludedColor();
        f << "esp.skeleton_occluded_r=" << soc[0] << "\n";
        f << "esp.skeleton_occluded_g=" << soc[1] << "\n";
        f << "esp.skeleton_occluded_b=" << soc[2] << "\n";
        f << "esp.skeleton_occluded_a=" << soc[3] << "\n";
        f << "esp.skeleton_thickness=" << Esp::GetSkeletonThickness() << "\n";
        f << "esp.skeleton_debug=" << (Esp::IsSkeletonDebug() ? 1 : 0) << "\n";

        f << "esp.fov_circle_enabled=" << (Esp::IsFovCircleEnabled() ? 1 : 0) << "\n";
        const float* fcc = Esp::GetFovCircleColor();
        f << "esp.fov_circle_color_r=" << fcc[0] << "\n";
        f << "esp.fov_circle_color_g=" << fcc[1] << "\n";
        f << "esp.fov_circle_color_b=" << fcc[2] << "\n";
        f << "esp.fov_circle_color_a=" << fcc[3] << "\n";

        f << "esp.weapon_enabled=" << (Esp::IsWeaponEnabled() ? 1 : 0) << "\n";
        const float* wc = Esp::GetWeaponColor();
        f << "esp.weapon_color_r=" << wc[0] << "\n";
        f << "esp.weapon_color_g=" << wc[1] << "\n";
        f << "esp.weapon_color_b=" << wc[2] << "\n";
        f << "esp.weapon_color_a=" << wc[3] << "\n";
        const float* woc = Esp::GetWeaponOccludedColor();
        f << "esp.weapon_occluded_r=" << woc[0] << "\n";
        f << "esp.weapon_occluded_g=" << woc[1] << "\n";
        f << "esp.weapon_occluded_b=" << woc[2] << "\n";
        f << "esp.weapon_occluded_a=" << woc[3] << "\n";

        f << "esp.flags_enabled=" << (Esp::IsFlagsEnabled() ? 1 : 0) << "\n";
        f << "esp.flags=" << (int)Esp::GetFlags() << "\n";

        f << "esp.oof_enabled=" << (Esp::IsOofEnabled() ? 1 : 0) << "\n";
        f << "esp.oof_radius_x=" << Esp::GetOofRadiusX() << "\n";
        f << "esp.oof_radius_y=" << Esp::GetOofRadiusY() << "\n";
        f << "esp.oof_width=" << Esp::GetOofWidth() << "\n";
        f << "esp.oof_height=" << Esp::GetOofHeight() << "\n";
        const float* ovc = Esp::GetOofVisibleColor();
        f << "esp.oof_visible_r=" << ovc[0] << "\n";
        f << "esp.oof_visible_g=" << ovc[1] << "\n";
        f << "esp.oof_visible_b=" << ovc[2] << "\n";
        f << "esp.oof_visible_a=" << ovc[3] << "\n";
        const float* ooc = Esp::GetOofOccludedColor();
        f << "esp.oof_occluded_r=" << ooc[0] << "\n";
        f << "esp.oof_occluded_g=" << ooc[1] << "\n";
        f << "esp.oof_occluded_b=" << ooc[2] << "\n";
        f << "esp.oof_occluded_a=" << ooc[3] << "\n";

        f << "esp.item_overlay_enabled=" << (Esp::IsItemOverlayEnabled() ? 1 : 0) << "\n";
        f << "esp.item_overlay_text=" << (Esp::IsItemOverlayText() ? 1 : 0) << "\n";
        f << "esp.item_overlay_distance=" << (Esp::IsItemOverlayDistance() ? 1 : 0) << "\n";
        f << "esp.item_overlay_max_distance=" << Esp::GetItemOverlayMaxDistance() << "\n";
        const float* ioc = Esp::GetItemOverlayColor();
        f << "esp.item_overlay_color_r=" << ioc[0] << "\n";
        f << "esp.item_overlay_color_g=" << ioc[1] << "\n";
        f << "esp.item_overlay_color_b=" << ioc[2] << "\n";
        f << "esp.item_overlay_color_a=" << ioc[3] << "\n";

        f << "esp.spectator_list_enabled=" << (Esp::IsSpectatorListEnabled() ? 1 : 0) << "\n";
        const float* slc = Esp::GetSpectatorListColor();
        f << "esp.spectator_list_color_r=" << slc[0] << "\n";
        f << "esp.spectator_list_color_g=" << slc[1] << "\n";
        f << "esp.spectator_list_color_b=" << slc[2] << "\n";
        f << "esp.spectator_list_color_a=" << slc[3] << "\n";

        const float* slp = Esp::GetSpectatorListPosition();
        f << "esp.spectator_list_x=" << slp[0] << "\n";
        f << "esp.spectator_list_y=" << slp[1] << "\n";

        f << "backtrack.enabled=" << (Backtrack::IsEnabled() ? 1 : 0) << "\n";
        f << "backtrack.team_check=" << (Backtrack::IsTeamCheck() ? 1 : 0) << "\n";
        const float* bvc = Backtrack::GetVisibleColor();
        f << "backtrack.color_r=" << bvc[0] << "\n";
        f << "backtrack.color_g=" << bvc[1] << "\n";
        f << "backtrack.color_b=" << bvc[2] << "\n";
        f << "backtrack.color_a=" << bvc[3] << "\n";
        const float* boc = Backtrack::GetOccludedColor();
        f << "backtrack.occluded_r=" << boc[0] << "\n";
        f << "backtrack.occluded_g=" << boc[1] << "\n";
        f << "backtrack.occluded_b=" << boc[2] << "\n";
        f << "backtrack.occluded_a=" << boc[3] << "\n";
        f << "backtrack.thickness=" << Backtrack::GetThickness() << "\n";

        f << "lagcomp.max_ticks=" << Lagcomp::GetMaxTicks() << "\n";

        f << "removals.flash=" << (Removals::IsFlashEnabled() ? 1 : 0) << "\n";
        f << "removals.smoke=" << (Removals::IsSmokeEnabled() ? 1 : 0) << "\n";

        f << "bombtimer.enabled=" << (BombTimer::IsEnabled() ? 1 : 0) << "\n";
        f << "bombtimer.hud=" << (BombTimer::IsHudEnabled() ? 1 : 0) << "\n";
        f << "bombtimer.defuse=" << (BombTimer::IsDefuseEnabled() ? 1 : 0) << "\n";
        f << "bombtimer.site=" << (BombTimer::IsSiteEnabled() ? 1 : 0) << "\n";
        f << "bombtimer.scale=" << BombTimer::GetScale() << "\n";
        const float* btc = BombTimer::GetColor();
        f << "bombtimer.color_r=" << btc[0] << "\n";
        f << "bombtimer.color_g=" << btc[1] << "\n";
        f << "bombtimer.color_b=" << btc[2] << "\n";
        f << "bombtimer.color_a=" << btc[3] << "\n";
        const float* btdc = BombTimer::GetDefuseColor();
        f << "bombtimer.defuse_color_r=" << btdc[0] << "\n";
        f << "bombtimer.defuse_color_g=" << btdc[1] << "\n";
        f << "bombtimer.defuse_color_b=" << btdc[2] << "\n";
        f << "bombtimer.defuse_color_a=" << btdc[3] << "\n";

        f << "world.skybox_enabled=" << (Skybox::IsEnabled() ? 1 : 0) << "\n";
        f << "world.skybox_index=" << Skybox::GetSelectedIndex() << "\n";
        f << "world.fog_enabled=" << (World::IsFogEnabled() ? 1 : 0) << "\n";
        f << "world.fog_density=" << World::GetFogDensity() << "\n";
        f << "world.fog_anisotropy=" << World::GetFogAnisotropy() << "\n";
        f << "world.fog_draw_distance=" << World::GetFogDrawDistance() << "\n";
        const float* wfc = World::GetFogColor();
        f << "world.fog_color_r=" << wfc[0] << "\n";
        f << "world.fog_color_g=" << wfc[1] << "\n";
        f << "world.fog_color_b=" << wfc[2] << "\n";
        f << "world.fog_color_a=" << wfc[3] << "\n";
        f << "world.bloom_enabled=" << (World::IsBloomEnabled() ? 1 : 0) << "\n";
        f << "world.bloom_value=" << World::GetBloomValue() << "\n";
        f << "world.gamma_enabled=" << (World::IsGammaEnabled() ? 1 : 0) << "\n";
        f << "world.gamma_value=" << World::GetGammaValue() << "\n";
        f << "world.dof_enabled=" << (World::IsDofEnabled() ? 1 : 0) << "\n";
        f << "world.dof_near_blurry=" << World::GetDofNearBlurry() << "\n";
        f << "world.dof_near_crisp=" << World::GetDofNearCrisp() << "\n";
        f << "world.dof_far_crisp=" << World::GetDofFarCrisp() << "\n";
        f << "world.dof_far_blurry=" << World::GetDofFarBlurry() << "\n";
        f << "world.wetness_enabled=" << (World::IsWetnessEnabled() ? 1 : 0) << "\n";
        f << "world.wetness_density=" << World::GetWetnessDensity() << "\n";
        f << "world.wetness_speed=" << World::GetWetnessSpeed() << "\n";
        f << "world.wind_enabled=" << (World::IsWindEnabled() ? 1 : 0) << "\n";
        f << "world.wind_strength=" << World::GetWindStrength() << "\n";
        f << "world.wind_direction=" << World::GetWindDirection() << "\n";
        f << "world.wind_turbulence=" << World::GetWindTurbulence() << "\n";
        f << "world.weather_enabled=" << (World::IsWeatherEnabled() ? 1 : 0) << "\n";
        f << "world.weather_type=" << World::GetWeatherType() << "\n";
        const float* wwc = World::GetWeatherColor();
        f << "world.weather_color_r=" << wwc[0] << "\n";
        f << "world.weather_color_g=" << wwc[1] << "\n";
        f << "world.weather_color_b=" << wwc[2] << "\n";
        f << "world.weather_color_a=" << wwc[3] << "\n";

        f << "world.tracer_enabled=" << (Effects::IsTracerEnabled() ? 1 : 0) << "\n";
        const float* ttc = Effects::GetTracerColor();
        f << "world.tracer_color_r=" << ttc[0] << "\n";
        f << "world.tracer_color_g=" << ttc[1] << "\n";
        f << "world.tracer_color_b=" << ttc[2] << "\n";
        f << "world.tracer_color_a=" << ttc[3] << "\n";
        f << "world.tracer_duration=" << Effects::GetTracerDuration() << "\n";

        f << "world.death_effect_enabled=" << (Effects::IsDeathEffectEnabled() ? 1 : 0) << "\n";
        const float* dec = Effects::GetDeathEffectColor();
        f << "world.death_effect_color_r=" << dec[0] << "\n";
        f << "world.death_effect_color_g=" << dec[1] << "\n";
        f << "world.death_effect_color_b=" << dec[2] << "\n";
        f << "world.death_effect_color_a=" << dec[3] << "\n";

        f << "esp.radar_enabled=" << (Radar::IsEnabled() ? 1 : 0) << "\n";

        f << "spotify.enabled=" << (Spotify::IsEnabled() ? 1 : 0) << "\n";
        const float* spc = Spotify::GetAccentColor();
        f << "spotify.accent_r=" << spc[0] << "\n";
        f << "spotify.accent_g=" << spc[1] << "\n";
        f << "spotify.accent_b=" << spc[2] << "\n";
        f << "spotify.accent_a=" << spc[3] << "\n";
        const float* spp = Spotify::GetPosition();
        f << "spotify.x=" << spp[0] << "\n";
        f << "spotify.y=" << spp[1] << "\n";
        f << "spotify.background=" << Spotify::GetBackgroundOpacity() << "\n";
        f << "spotify.radius=" << Spotify::GetCornerRadius() << "\n";
        f << "spotify.progress=" << (Spotify::IsShowProgress() ? 1 : 0) << "\n";
        f << "spotify.time=" << (Spotify::IsShowTime() ? 1 : 0) << "\n";
        f << "spotify.artist=" << (Spotify::IsShowArtist() ? 1 : 0) << "\n";

        f << "grenade.enabled=" << (Grenade::IsEnabled() ? 1 : 0) << "\n";
        f << "grenade.bounces=" << (Grenade::IsShowBounces() ? 1 : 0) << "\n";
        f << "grenade.landing=" << (Grenade::IsShowLanding() ? 1 : 0) << "\n";
        f << "grenade.aura=" << (Grenade::IsShowAura() ? 1 : 0) << "\n";
        const float* gc = Grenade::GetColor();
        f << "grenade.color_r=" << gc[0] << "\n";
        f << "grenade.color_g=" << gc[1] << "\n";
        f << "grenade.color_b=" << gc[2] << "\n";
        f << "grenade.color_a=" << gc[3] << "\n";
        const float* gsc = Grenade::GetSmokeColor();
        f << "grenade.smoke_color_r=" << gsc[0] << "\n";
        f << "grenade.smoke_color_g=" << gsc[1] << "\n";
        f << "grenade.smoke_color_b=" << gsc[2] << "\n";
        f << "grenade.smoke_color_a=" << gsc[3] << "\n";
        const float* gfc = Grenade::GetFireColor();
        f << "grenade.fire_color_r=" << gfc[0] << "\n";
        f << "grenade.fire_color_g=" << gfc[1] << "\n";
        f << "grenade.fire_color_b=" << gfc[2] << "\n";
        f << "grenade.fire_color_a=" << gfc[3] << "\n";
        f << "grenade.thickness=" << Grenade::GetThickness() << "\n";

        f << "thirdperson.enabled=" << (ThirdPerson::IsEnabled() ? 1 : 0) << "\n";
        f << "thirdperson.key=" << ThirdPerson::GetKey() << "\n";
        f << "thirdperson.distance=" << ThirdPerson::GetDistance() << "\n";

        f << "trigger.enabled=" << (Triggerbot::IsEnabled() ? 1 : 0) << "\n";
        f << "trigger.key=" << Triggerbot::GetKey() << "\n";
        f << "trigger.team_check=" << (Triggerbot::GetTeamCheck() ? 1 : 0) << "\n";
        f << "trigger.hitboxes=" << (unsigned int)Triggerbot::GetHitboxes() << "\n";
        f << "trigger.delay=" << Triggerbot::GetDelayMs() << "\n";
        f << "trigger.seed_trigger=" << (Triggerbot::IsSeedTrigger() ? 1 : 0) << "\n";

        f << "aim.enabled=" << (Aim::IsEnabled() ? 1 : 0) << "\n";
        f << "aim.key=" << Aim::GetKey() << "\n";
        f << "aim.team_check=" << (Aim::IsTeamCheck() ? 1 : 0) << "\n";
        f << "aim.hitboxes=" << (unsigned int)Aim::GetHitboxes() << "\n";
        f << "aim.fov=" << Aim::GetFov() << "\n";
        f << "aim.smooth=" << Aim::GetSmooth() << "\n";
        f << "aim.multipoint=" << (Aim::IsMultiPoint() ? 1 : 0) << "\n";
        f << "aim.multipoint_scale=" << Aim::GetMultiPointScale() << "\n";
        f << "aim.humanize=" << (Aim::IsHumanize() ? 1 : 0) << "\n";
        f << "aim.humanize_amount=" << Aim::GetHumanizeAmount() << "\n";
        f << "aim.priority=" << Aim::GetPriority() << "\n";

        f << "rcs.enabled=" << (Rcs::IsEnabled() ? 1 : 0) << "\n";
        f << "rcs.pitch=" << Rcs::GetPitch() << "\n";
        f << "rcs.yaw=" << Rcs::GetYaw() << "\n";
        f << "rcs.start_bullet=" << Rcs::GetStartBullet() << "\n";
        f << "rcs.dampening=" << Rcs::GetDampening() << "\n";

        f << "combat.min_damage_pistol=" << SemiRage::GetMinDamage(0) << "\n";
        f << "combat.min_damage_smg=" << SemiRage::GetMinDamage(1) << "\n";
        f << "combat.min_damage_rifle=" << SemiRage::GetMinDamage(2) << "\n";
        f << "combat.min_damage_shotgun=" << SemiRage::GetMinDamage(3) << "\n";
        f << "combat.min_damage_sniper=" << SemiRage::GetMinDamage(4) << "\n";
        f << "combat.min_damage_other=" << SemiRage::GetMinDamage(5) << "\n";

        f << "combat.hitchance_pistol=" << SemiRage::GetHitchance(0) << "\n";
        f << "combat.hitchance_smg=" << SemiRage::GetHitchance(1) << "\n";
        f << "combat.hitchance_rifle=" << SemiRage::GetHitchance(2) << "\n";
        f << "combat.hitchance_shotgun=" << SemiRage::GetHitchance(3) << "\n";
        f << "combat.hitchance_sniper=" << SemiRage::GetHitchance(4) << "\n";
        f << "combat.hitchance_other=" << SemiRage::GetHitchance(5) << "\n";

        f << "combat.fov_pistol=" << SemiRage::GetFov(0) << "\n";
        f << "combat.fov_smg=" << SemiRage::GetFov(1) << "\n";
        f << "combat.fov_rifle=" << SemiRage::GetFov(2) << "\n";
        f << "combat.fov_shotgun=" << SemiRage::GetFov(3) << "\n";
        f << "combat.fov_sniper=" << SemiRage::GetFov(4) << "\n";
        f << "combat.fov_other=" << SemiRage::GetFov(5) << "\n";

        f << "combat.enabled=" << (SemiRage::IsEnabled() ? 1 : 0) << "\n";
        f << "combat.shot_delay=" << SemiRage::GetShotDelay() << "\n";
        f << "combat.smoothing=" << SemiRage::GetSmoothing() << "\n";
        f << "combat.reaction_time=" << SemiRage::GetReactionTime() << "\n";
        f << "combat.hitboxes=" << SemiRage::GetHitboxes() << "\n";
        f << "combat.autofire=" << (SemiRage::IsAutoFire() ? 1 : 0) << "\n";
        f << "combat.autoscope=" << (SemiRage::IsAutoScope() ? 1 : 0) << "\n";
        f << "combat.autostop=" << (SemiRage::IsAutoStop() ? 1 : 0) << "\n";
        f << "combat.autowall=" << (SemiRage::IsAutoWall() ? 1 : 0) << "\n";

        f << "crosshair.penetration_enabled=" << (SemiRage::IsPenetrationCrosshairEnabled() ? 1 : 0) << "\n";
        f << "crosshair.opacity=" << SemiRage::GetPenetrationCrosshairOpacity() << "\n";
        const float* penCrosshairPenetrable = SemiRage::GetPenetrationCrosshairPenetrableColor();
        f << "crosshair.penetrable_r=" << penCrosshairPenetrable[0] << "\n";
        f << "crosshair.penetrable_g=" << penCrosshairPenetrable[1] << "\n";
        f << "crosshair.penetrable_b=" << penCrosshairPenetrable[2] << "\n";
        f << "crosshair.penetrable_a=" << penCrosshairPenetrable[3] << "\n";
        const float* penCrosshairBlocked = SemiRage::GetPenetrationCrosshairBlockedColor();
        f << "crosshair.blocked_r=" << penCrosshairBlocked[0] << "\n";
        f << "crosshair.blocked_g=" << penCrosshairBlocked[1] << "\n";
        f << "crosshair.blocked_b=" << penCrosshairBlocked[2] << "\n";
        f << "crosshair.blocked_a=" << penCrosshairBlocked[3] << "\n";

        f << "movement.bhop=" << (Movement::IsBhop() ? 1 : 0) << "\n";
        f << "movement.quick_peek=" << (Movement::IsQuickPeek() ? 1 : 0) << "\n";
        f << "movement.quick_peek_mode=" << Movement::GetQuickPeekMode() << "\n";
        f << "movement.quick_peek_key=" << Movement::GetQuickPeekKey() << "\n";
        const float* qpc = Movement::GetQuickPeekColor();
        f << "movement.quick_peek_color_r=" << qpc[0] << "\n";
        f << "movement.quick_peek_color_g=" << qpc[1] << "\n";
        f << "movement.quick_peek_color_b=" << qpc[2] << "\n";
        f << "movement.quick_peek_color_a=" << qpc[3] << "\n";

        for (int i = 0; i < SkinCatalog::WeaponCount(); i++) {
            const int defIndex = SkinCatalog::WeaponAt(i).defIndex;
            const int teams[2] = { Skins::kTeamT, Skins::kTeamCT };
            const char* teamKeys[2] = { "t", "ct" };
            for (int t = 0; t < 2; t++) {
                const Skins::Entry entry = Skins::GetEntry(i, teams[t]);
                if (entry.kit <= 0 && entry.model <= 0) continue;

                f << "skins." << defIndex << "." << teamKeys[t] << ".kit=" << entry.kit << "\n";
                f << "skins." << defIndex << "." << teamKeys[t] << ".wear=" << entry.wear << "\n";
                f << "skins." << defIndex << "." << teamKeys[t] << ".seed=" << entry.seed << "\n";
                if (entry.model > 0) {
                    f << "skins." << defIndex << "." << teamKeys[t] << ".model=" << entry.model << "\n";
                }
            }
        }

        {
            const int gloveTeams[2] = { Gloves::kTeamT, Gloves::kTeamCT };
            const char* gloveTeamKeys[2] = { "t", "ct" };
            for (int t = 0; t < 2; t++) {
                const Gloves::Entry entry = Gloves::GetEntry(gloveTeams[t]);
                if (entry.model <= 0) continue;
                f << "gloves." << gloveTeamKeys[t] << ".model=" << entry.model << "\n";
                f << "gloves." << gloveTeamKeys[t] << ".kit=" << entry.kit << "\n";
                f << "gloves." << gloveTeamKeys[t] << ".wear=" << entry.wear << "\n";
                f << "gloves." << gloveTeamKeys[t] << ".seed=" << entry.seed << "\n";
            }
        }

        {
            const int agentDefs[2] = { Agents::GetDef(Agents::kTeamT), Agents::GetDef(Agents::kTeamCT) };
            const char* agentTeamKeys[2] = { "t", "ct" };
            for (int t = 0; t < 2; t++) {
                if (agentDefs[t] > 0) {
                    f << "agents." << agentTeamKeys[t] << ".def=" << agentDefs[t] << "\n";
                }
            }
        }

        {
            f << "helper.enabled=" << (GrenadeHelper::IsEnabled() ? 1 : 0) << "\n";
            f << "helper.visible=" << (GrenadeHelper::IsVisible() ? 1 : 0) << "\n";
            f << "helper.radius=" << GrenadeHelper::GetCircleRadius() << "\n";
            f << "helper.thickness=" << GrenadeHelper::GetCircleThickness() << "\n";
            f << "helper.text_size=" << GrenadeHelper::GetTextSize() << "\n";
            f << "helper.add_key=" << GrenadeHelper::GetAddKey() << "\n";
            f << "helper.delete_key=" << GrenadeHelper::GetDeleteKey() << "\n";
            f << "helper.filter_smoke=" << (GrenadeHelper::GetFilter(0) ? 1 : 0) << "\n";
            f << "helper.filter_molotov=" << (GrenadeHelper::GetFilter(1) ? 1 : 0) << "\n";
            f << "helper.filter_frag=" << (GrenadeHelper::GetFilter(2) ? 1 : 0) << "\n";
            f << "helper.filter_flash=" << (GrenadeHelper::GetFilter(3) ? 1 : 0) << "\n";
            const float* hcc = GrenadeHelper::GetCircleColor();
            f << "helper.circle_color_r=" << hcc[0] << "\n";
            f << "helper.circle_color_g=" << hcc[1] << "\n";
            f << "helper.circle_color_b=" << hcc[2] << "\n";
            f << "helper.circle_color_a=" << hcc[3] << "\n";
            const float* hac = GrenadeHelper::GetActiveColor();
            f << "helper.active_color_r=" << hac[0] << "\n";
            f << "helper.active_color_g=" << hac[1] << "\n";
            f << "helper.active_color_b=" << hac[2] << "\n";
            f << "helper.active_color_a=" << hac[3] << "\n";
            const float* hlc = GrenadeHelper::GetLineColor();
            f << "helper.line_color_r=" << hlc[0] << "\n";
            f << "helper.line_color_g=" << hlc[1] << "\n";
            f << "helper.line_color_b=" << hlc[2] << "\n";
            f << "helper.line_color_a=" << hlc[3] << "\n";
            const float* htc = GrenadeHelper::GetTextColor();
            f << "helper.text_color_r=" << htc[0] << "\n";
            f << "helper.text_color_g=" << htc[1] << "\n";
            f << "helper.text_color_b=" << htc[2] << "\n";
            f << "helper.text_color_a=" << htc[3] << "\n";
        }

        f << "menu.key=" << Renderer::GetMenuKey() << "\n";
        f << "menu.unload_key=" << Renderer::GetUnloadKey() << "\n";
        f << "menu.accent_r=" << Style::Accent.x << "\n";
        f << "menu.accent_g=" << Style::Accent.y << "\n";
        f << "menu.accent_b=" << Style::Accent.z << "\n";

        g_currentName = name;
        InterlockedExchange(&g_configActive, 1);
        return true;
    }

    bool Load(const std::string& name) {
        std::ifstream f(PathFor(name));
        if (!f.is_open()) return false;

        EspData esp;
        BacktrackData backtrackData;
        MiscData misc;
        int lagcompMaxTicks = Lagcomp::GetMaxTicks();
        MovementData movement;
        HelperData helperData;
        SkinsData skins;
        GlovesData gloves;
        AgentsData agents;

        std::string line;
        while (std::getline(f, line)) {
            size_t start = line.find_first_not_of(" \t\r\n");
            if (start == std::string::npos) continue;
            size_t end = line.find_last_not_of(" \t\r\n");
            line = line.substr(start, end - start + 1);
            if (line.empty() || line[0] == '#' || line[0] == ';') continue;

            auto eq = line.find('=');
            if (eq == std::string::npos) continue;

            std::string key = line.substr(0, eq);
            std::string val = line.substr(eq + 1);

            if (key == "lagcomp.max_ticks") {
                lagcompMaxTicks = ParseInt(val, lagcompMaxTicks);
            }
            else if (key.rfind("chams.", 0) == 0) {
                ParseChamsKey(key, val);
            }
            else if (key.rfind("glow.", 0) == 0) {
                ParseGlowKey(key, val);
            }
            else if (key.rfind("esp.", 0) == 0) {
                ParseEspKey(key, val, esp);
            }
            else if (key.rfind("backtrack.", 0) == 0) {
                ParseBacktrackKey(key, val, backtrackData);
            }
            else if (key.rfind("movement.", 0) == 0) {
                ParseMovementKey(key, val, movement);
            }
            else if (key.rfind("helper.", 0) == 0) {
                ParseHelperKey(key, val, helperData);
            }
            else if (key.rfind("skins.", 0) == 0) {
                ParseSkinsKey(key, val, skins);
            }
            else if (key.rfind("gloves.", 0) == 0) {
                ParseGlovesKey(key, val, gloves);
            }
            else if (key.rfind("agents.", 0) == 0) {
                ParseAgentsKey(key, val, agents);
            }
            else {
                ParseMiscKey(key, val, misc);
            }
        }

        Esp::SetEnabled(esp.enabled);
        Esp::SetTeamCheck(esp.teamCheck);
        Esp::SetBoxEnabled(esp.boxEnabled);
        Esp::SetBoxStyle(esp.boxStyle);
        Esp::SetBoxFillEnabled(esp.boxFill);
        Esp::SetBoxOutlineEnabled(esp.boxOutline);
        Esp::SetBoxCornerLength(esp.boxCornerLength);
        Esp::SetBoxVisibleColor(esp.boxVisible);
        Esp::SetBoxOccludedColor(esp.boxOccluded);
        Esp::SetBoxFillColor(esp.boxFillColor);

        Esp::SetHealthEnabled(esp.healthEnabled);
        Esp::SetHealthPosition(esp.healthPosition);
        Esp::SetHealthStyle(esp.healthStyle);
        Esp::SetHealthColor(esp.healthColor);
        Esp::SetHealthLowColor(esp.healthLow);
        Esp::SetHealthHighColor(esp.healthHigh);
        Esp::SetHealthShowValue(esp.healthShowValue);
        Esp::SetHealthThickness(esp.healthThickness);

        Esp::SetAmmoEnabled(esp.ammoEnabled);
        Esp::SetAmmoPosition(esp.ammoPosition);
        Esp::SetAmmoColor(esp.ammoColor);
        Esp::SetAmmoShowValue(esp.ammoShowValue);
        Esp::SetAmmoThickness(esp.ammoThickness);

        Esp::SetNameEnabled(esp.nameEnabled);
        Esp::SetNamePosition(esp.namePosition);
        Esp::SetNameColor(esp.nameColor);
        Esp::SetNameOccludedColor(esp.nameOccluded);

        Esp::SetSkeletonEnabled(esp.skeletonEnabled);
        Esp::SetSkeletonColor(esp.skeletonColor);
        Esp::SetSkeletonOccludedColor(esp.skeletonOccluded);
        Esp::SetSkeletonThickness(esp.skeletonThickness);
        Esp::SetSkeletonDebug(esp.skeletonDebug);

        Esp::SetFovCircleEnabled(esp.fovCircleEnabled);
        Esp::SetFovCircleColor(esp.fovCircleColor);

        Esp::SetWeaponEnabled(esp.weaponEnabled);
        Esp::SetWeaponColor(esp.weaponColor);
        Esp::SetWeaponOccludedColor(esp.weaponOccluded);

        Esp::SetFlagsEnabled(esp.flagsEnabled);
        Esp::SetFlags((uint32_t)esp.flags);

        Esp::SetOofEnabled(esp.oofEnabled);
        Esp::SetOofRadiusX(esp.oofRadiusX);
        Esp::SetOofRadiusY(esp.oofRadiusY);
        Esp::SetOofWidth(esp.oofWidth);
        Esp::SetOofHeight(esp.oofHeight);
        Esp::SetOofVisibleColor(esp.oofVisible);
        Esp::SetOofOccludedColor(esp.oofOccluded);
        Esp::SetItemOverlayEnabled(esp.itemOverlayEnabled);
        Esp::SetItemOverlayText(esp.itemOverlayText);
        Esp::SetItemOverlayDistance(esp.itemOverlayDistance);
        Esp::SetItemOverlayMaxDistance(esp.itemOverlayMaxDistance);
        Esp::SetItemOverlayColor(esp.itemOverlayColor);
        Esp::SetSpectatorListEnabled(esp.spectatorListEnabled);
        Esp::SetSpectatorListColor(esp.spectatorListColor);

        const float spectatorPosition[2] = { esp.spectatorListX, esp.spectatorListY };
        Esp::SetSpectatorListPosition(spectatorPosition);

        Backtrack::SetEnabled(backtrackData.enabled);
        Backtrack::SetTeamCheck(backtrackData.teamCheck);
        Backtrack::SetVisibleColor(backtrackData.visibleColor);
        Backtrack::SetOccludedColor(backtrackData.occludedColor);
        Backtrack::SetThickness(backtrackData.thickness);

        Lagcomp::SetMaxTicks(lagcompMaxTicks);

        Removals::SetFlashEnabled(misc.removalsFlash);
        Removals::SetSmokeEnabled(misc.removalsSmoke);

        BombTimer::SetEnabled(misc.bombTimerEnabled);
        BombTimer::SetHudEnabled(misc.bombTimerHud);
        BombTimer::SetDefuseEnabled(misc.bombTimerDefuse);
        BombTimer::SetSiteEnabled(misc.bombTimerSite);
        BombTimer::SetScale(misc.bombTimerScale);
        BombTimer::SetColor(misc.bombTimerColor);
        BombTimer::SetDefuseColor(misc.bombTimerDefuseColor);

        Skybox::SetEnabled(misc.skyboxEnabled);
        Skybox::SetSelectedIndex(misc.skyboxIndex);

        World::SetFogEnabled(misc.fogEnabled);
        World::SetFogDensity(misc.fogDensity);
        World::SetFogAnisotropy(misc.fogAnisotropy);
        World::SetFogDrawDistance(misc.fogDrawDistance);
        World::SetFogColor(misc.fogColor);
        World::SetBloomEnabled(misc.bloomEnabled);
        World::SetBloomValue(misc.bloomValue);
        World::SetGammaEnabled(misc.gammaEnabled);
        World::SetGammaValue(misc.gammaValue);
        World::SetDofEnabled(misc.dofEnabled);
        World::SetDofNearBlurry(misc.dofNearBlurry);
        World::SetDofNearCrisp(misc.dofNearCrisp);
        World::SetDofFarCrisp(misc.dofFarCrisp);
        World::SetDofFarBlurry(misc.dofFarBlurry);
        World::SetWetnessEnabled(misc.wetnessEnabled);
        World::SetWetnessDensity(misc.wetnessDensity);
        World::SetWetnessSpeed(misc.wetnessSpeed);
        World::SetWindEnabled(misc.windEnabled);
        World::SetWindStrength(misc.windStrength);
        World::SetWindDirection(misc.windDirection);
        World::SetWindTurbulence(misc.windTurbulence);
        World::SetWeatherEnabled(misc.weatherEnabled);
        World::SetWeatherType(misc.weatherType);
        World::SetWeatherColor(misc.weatherColor);

        Effects::SetTracerEnabled(misc.tracerEnabled);
        Effects::SetTracerColor(misc.tracerColor);
        Effects::SetTracerDuration(misc.tracerDuration);

        Effects::SetDeathEffectEnabled(misc.deathEffectEnabled);
        Effects::SetDeathEffectColor(misc.deathEffectColor);

        Radar::SetEnabled(esp.radarEnabled);

        Spotify::SetEnabled(misc.spotifyEnabled);
        Spotify::SetAccentColor(misc.spotifyAccent);
        Spotify::SetBackgroundOpacity(misc.spotifyBackground);
        Spotify::SetCornerRadius(misc.spotifyRadius);
        Spotify::SetShowProgress(misc.spotifyProgress);
        Spotify::SetShowTime(misc.spotifyTime);
        Spotify::SetShowArtist(misc.spotifyArtist);

        const float spotifyPosition[2] = { misc.spotifyX, misc.spotifyY };
        Spotify::SetPosition(spotifyPosition);

        Grenade::SetEnabled(misc.grenadeEnabled);
        Grenade::SetShowBounces(misc.grenadeBounces);
        Grenade::SetShowLanding(misc.grenadeLanding);
        Grenade::SetShowAura(misc.grenadeAura);
        Grenade::SetColor(misc.grenadeColor);
        Grenade::SetSmokeColor(misc.grenadeSmokeColor);
        Grenade::SetFireColor(misc.grenadeFireColor);
        Grenade::SetThickness(misc.grenadeThickness);

        ThirdPerson::SetEnabled(misc.thirdPersonEnabled);
        ThirdPerson::SetKey(misc.thirdPersonKey);
        ThirdPerson::SetDistance(misc.thirdPersonDistance);

        Triggerbot::SetEnabled(misc.triggerEnabled);
        Triggerbot::SetKey(misc.triggerKey);
        Triggerbot::SetTeamCheck(misc.triggerTeamCheck);
        Triggerbot::SetHitboxes(misc.triggerHitboxes);
        Triggerbot::SetDelayMs(misc.triggerDelay);
        Triggerbot::SetSeedTrigger(misc.triggerSeedTrigger);

        Aim::SetEnabled(misc.aimEnabled);
        Aim::SetKey(misc.aimKey);
        Aim::SetTeamCheck(misc.aimTeamCheck);
        Aim::SetHitboxes(misc.aimHitboxes);
        Aim::SetFov(misc.aimFov);
        Aim::SetSmooth(misc.aimSmooth);
        Aim::SetMultiPoint(misc.aimMultiPoint);
        Aim::SetMultiPointScale(misc.aimMultiPointScale);
        Aim::SetHumanize(misc.aimHumanize);
        Aim::SetHumanizeAmount(misc.aimHumanizeAmount);
        Aim::SetPriority(misc.aimPriority);

        Rcs::SetEnabled(misc.rcsEnabled);
        Rcs::SetPitch(misc.rcsPitch);
        Rcs::SetYaw(misc.rcsYaw);
        Rcs::SetStartBullet(misc.rcsStartBullet);
        Rcs::SetDampening(misc.rcsDampening);

        for (int i = 0; i < 6; ++i) {
            SemiRage::SetMinDamage(i, misc.combatMinDamage[i]);
            SemiRage::SetHitchance(i, misc.combatHitchance[i]);
            SemiRage::SetFov(i, misc.combatFov[i]);
        }

        SemiRage::SetEnabled(misc.combatEnabled);
        SemiRage::SetShotDelay(misc.combatShotDelay);
        SemiRage::SetSmoothing(misc.combatSmoothing);
        SemiRage::SetReactionTime(misc.combatReactionTime);
        SemiRage::SetHitboxes(misc.combatHitboxes);
        SemiRage::SetAutoFire(misc.combatAutoFire);
        SemiRage::SetAutoScope(misc.combatAutoScope);
        SemiRage::SetAutoStop(misc.combatAutoStop);
        SemiRage::SetAutoWall(misc.combatAutoWall);

        SemiRage::SetPenetrationCrosshairEnabled(misc.penCrosshairEnabled);
        SemiRage::SetPenetrationCrosshairOpacity(misc.penCrosshairOpacity);
        SemiRage::SetPenetrationCrosshairPenetrableColor(misc.penCrosshairPenetrable);
        SemiRage::SetPenetrationCrosshairBlockedColor(misc.penCrosshairBlocked);

        Movement::SetBhop(movement.bhop);
        Movement::SetQuickPeekMode(movement.quickPeekMode);
        Movement::SetQuickPeekKey(movement.quickPeekKey);
        Movement::SetQuickPeekColor(movement.quickPeekColor);
        Movement::SetQuickPeek(movement.quickPeek);

        for (int i = 0; i < SkinCatalog::WeaponCount(); i++) {
            Skins::ResetEntry(i);
        }

        for (const auto& entry : skins.entries) {
            const int index = Skins::IndexForDefIndex(entry.defIndex);
            if (index < 0) continue;

            const int teams[2] = { entry.team ? entry.team : Skins::kTeamT,
                                   entry.team ? entry.team : Skins::kTeamCT };
            const int count = entry.team ? 1 : 2;
            for (int t = 0; t < count; t++) {
                Skins::SetKit(index, teams[t], entry.kit);
                Skins::SetWear(index, teams[t], entry.wear);
                Skins::SetSeed(index, teams[t], entry.seed);
                Skins::SetModel(index, teams[t], entry.model);
            }
        }

        Gloves::ResetEntry(Gloves::kTeamT);
        Gloves::ResetEntry(Gloves::kTeamCT);
        for (const auto& entry : gloves.entries) {
            const int team = entry.team ? entry.team : Gloves::kTeamT;
            Gloves::SetModel(team, entry.model);
            if (entry.model > 0) {
                Gloves::SetKit(team, entry.kit);
            }
            Gloves::SetWear(team, entry.wear);
            Gloves::SetSeed(team, entry.seed);
        }

        Agents::SetDef(Agents::kTeamT, agents.defT);
        Agents::SetDef(Agents::kTeamCT, agents.defCT);

        GrenadeHelper::SetEnabled(helperData.enabled);
        GrenadeHelper::SetVisible(helperData.visible);
        GrenadeHelper::SetCircleRadius(helperData.radius);
        GrenadeHelper::SetCircleThickness(helperData.thickness);
        GrenadeHelper::SetTextSize(helperData.textSize);
        GrenadeHelper::SetAddKey(helperData.addKey);
        GrenadeHelper::SetDeleteKey(helperData.deleteKey);
        for (int i = 0; i < 4; ++i) {
            GrenadeHelper::SetFilter(i, helperData.filter[i]);
        }
        GrenadeHelper::SetCircleColor(helperData.circleColor);
        GrenadeHelper::SetActiveColor(helperData.activeColor);
        GrenadeHelper::SetLineColor(helperData.lineColor);
        GrenadeHelper::SetTextColor(helperData.textColor);

        Renderer::SetMenuKey(misc.menuKey);
        Renderer::SetUnloadKey(misc.unloadKey);
        Style::SetAccent(misc.accent[0], misc.accent[1], misc.accent[2]);
        Style::Apply();

        g_currentName = name;
        InterlockedExchange(&g_configActive, 1);
        return true;
    }

    void DisableAll() {
        InterlockedExchange(&g_configActive, 0);
        InterlockedExchange(&g_reapplyPending, 0);

        for (int t = 0; t < (int)Chams::Target::Count; ++t) {
            Chams::SetTargetEnabled((Chams::Target)t, false);
        }

        for (int t = 0; t < (int)Glow::Target::Count; ++t) {
            Glow::SetEnabled((Glow::Target)t, false);
        }

        Esp::SetEnabled(false);
        Esp::SetBoxEnabled(false);
        Esp::SetBoxFillEnabled(false);
        Esp::SetBoxOutlineEnabled(false);
        Esp::SetHealthEnabled(false);
        Esp::SetAmmoEnabled(false);
        Esp::SetNameEnabled(false);
        Esp::SetSkeletonEnabled(false);
        Esp::SetFovCircleEnabled(false);
        Esp::SetWeaponEnabled(false);
        Esp::SetFlagsEnabled(false);
        Esp::SetOofEnabled(false);
        Esp::SetItemOverlayEnabled(false);
        Esp::SetSpectatorListEnabled(false);

        Backtrack::SetEnabled(false);
        Removals::SetFlashEnabled(false);
        Removals::SetSmokeEnabled(false);

        BombTimer::SetEnabled(false);
        BombTimer::SetHudEnabled(false);
        BombTimer::SetDefuseEnabled(false);
        BombTimer::SetSiteEnabled(false);

        Skybox::SetEnabled(false);

        World::SetFogEnabled(false);
        World::SetBloomEnabled(false);
        World::SetGammaEnabled(false);
        World::SetDofEnabled(false);
        World::SetWetnessEnabled(false);
        World::SetWindEnabled(false);
        World::SetWeatherEnabled(false);

        Effects::SetTracerEnabled(false);
        Effects::SetDeathEffectEnabled(false);
        Radar::SetEnabled(false);
        Spotify::SetEnabled(false);

        Grenade::SetEnabled(false);
        ThirdPerson::SetEnabled(false);
        Triggerbot::SetEnabled(false);
        Triggerbot::SetSeedTrigger(false);
        Aim::SetEnabled(false);
        Rcs::SetEnabled(false);
        SemiRage::SetEnabled(false);
        SemiRage::SetPenetrationCrosshairEnabled(false);

        Movement::SetBhop(false);
        Movement::SetQuickPeek(false);
        Movement::SetQuickPeekMode(0);

        Skins::SetEnabled(false);
        Agents::SetEnabled(false);

        GrenadeHelper::SetEnabled(false);

        Log("[Lavender] Panic: all features disabled\n");
    }

    bool Delete(const std::string& name) {
        if (name.empty()) return false;
        std::error_code ec;
        return std::filesystem::remove(PathFor(name), ec);
    }

    const std::string& GetCurrentName() { return g_currentName; }
    const std::string& GetDirectory() { return g_directory; }

    void RequestReapply() {
        InterlockedExchange(&g_reapplyPending, 1);
    }

    void ProcessReapply() {
        if (InterlockedExchange(&g_reapplyPending, 0) == 0) return;
        if (InterlockedCompareExchange(&g_configActive, 0, 0) == 0) return;

        const std::string name = g_currentName;
        if (name.empty()) return;

        Load(name);
    }
}