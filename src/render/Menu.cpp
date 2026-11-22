#include "pch.h"
#include "Menu.h"
#include "Style.h"
#include "Widgets.h"
#include "imgui.h"
#include "imgui_internal.h"
#include <functional>
#include "../core/features/visuals/chams/Chams.h"
#include "../core/features/visuals/chams/Materials.h"
#include "../core/features/visuals/esp/Esp.h"
#include "../core/features/visuals/glow/Glow.h"
#include "../core/features/visuals/removals/Removals.h"
#include "../core/features/visuals/skybox/Skybox.h"
#include "../core/features/visuals/world/World.h"
#include "../core/features/visuals/effects/Effects.h"
#include "../core/features/visuals/radar/Radar.h"
#include "../core/features/visuals/spotify/Spotify.h"
#include "../core/features/visuals/bombtimer/BombTimer.h"
#include "../core/features/visuals/thirdperson/ThirdPerson.h"
#include "../core/features/visuals/backtrack/Backtrack.h"
#include "../core/features/combat/legit/Legit.h"
#include "../core/features/visuals/crosshair/PenCrosshair.h"
#include "../core/features/visuals/grenade/Grenade.h"
#include "../core/features/visuals/grenade/GrenadeHelper.h"
#include "../core/features/movement/Movement.h"
#include "../core/features/movement/MovementExtras.h"
#include "../core/features/movement/doli/doli_features.h"
#include "../core/features/movement/doli/doli_indicators.h"
#include "../core/features/movement/doli/doli_velocity_hud.h"
#include "../core/features/movement/doli/doli_pixelfinder.h"
#include "../core/features/movement/doli/doli_feedback.h"
#include "../core/features/skins/Skins.h"
#include "../core/features/skins/SkinCatalog.h"
#include "../core/features/skins/KnifeCatalog.h"
#include "../core/features/skins/KnifeKits.h"
#include "../core/features/skins/GloveCatalog.h"
#include "../core/features/skins/Gloves.h"
#include "../core/features/skins/AgentCatalog.h"
#include "../core/features/skins/Agents.h"
#include "../core/features/skins/SkinPreview.h"
#include "../core/features/combat/Lagcomp.h"
#include "../core/config/ConfigManager.h"
#include "../core/steam/SteamUser.h"
#include "Renderer.h"
#include "Blur.h"

namespace Menu {

    enum Page {
        PAGE_AIM = 0, PAGE_TRIGGER,
        PAGE_CHAMS, PAGE_GLOW, PAGE_ESP, PAGE_INFO, PAGE_BACKTRACK, PAGE_ITEMS, PAGE_MISC,
        PAGE_WORLD, PAGE_GRENADES,
        PAGE_MOVEMENT,
        PAGE_SKINS,
        PAGE_MENU, PAGE_CONFIG,
        PAGE_COUNT
    };

    static int g_page = PAGE_AIM;
    static int g_legitGroup = 0;
    static int g_menuKey = VK_INSERT;
    static int g_unloadKey = VK_END;
    static char g_configNameBuf[64] = "default";
    static std::string g_pendingDelete;

    static const char* kPageTitles[] = {
        "Aimbot", "Triggerbot",
        "Chams", "Glow", "ESP", "Info", "Backtrack", "Items", "Misc",
        "World", "Grenades",
        "Movement",
        "Skins",
        "Menu", "Config"
    };
    static const char* kPageSubtitles[] = {
        "legit aim assist", "auto fire",
        "material rendering", "outline glow", "player overlay", "health & names",
        "lag compensation", "weapon chams", "utility & HUD",
        "map effects", "helper lines",
        "movement & tricks",
        "finishes & gloves",
        "appearance", "profiles"
    };
    static_assert(IM_ARRAYSIZE(kPageTitles) == PAGE_COUNT, "page titles must match");
    static_assert(IM_ARRAYSIZE(kPageSubtitles) == PAGE_COUNT, "page subtitles must match");

    struct NavSection {
        const char* name;
        int first;
        int last;
    };
    static const NavSection kSections[] = {
        { "COMBAT",   PAGE_AIM,      PAGE_TRIGGER },
        { "VISUALS",  PAGE_CHAMS,    PAGE_MISC },
        { "WORLD",    PAGE_WORLD,    PAGE_GRENADES },
        { "MOVEMENT", PAGE_MOVEMENT, PAGE_MOVEMENT },
        { "SKINS",    PAGE_SKINS,    PAGE_SKINS },
        { "SYSTEM",   PAGE_MENU,     PAGE_CONFIG },
    };

    static int g_openSection = -1;
    static float g_sectionAnim[IM_ARRAYSIZE(kSections)] = {};
    static bool g_navInit = false;

    static int SectionOfPage(int page) {
        for (int s = 0; s < IM_ARRAYSIZE(kSections); ++s) {
            if (page >= kSections[s].first && page <= kSections[s].last) return s;
        }
        return -1;
    }

    static const char* kDoliBindModes[] = { "Always", "Hold", "Toggle" };
    static const char* kPixelSurfMethods[] = { "Default", "Altitude" };
    static const char* kEdgeBugMethods[] = { "Default", "Strafe one" };
    static const char* kBlockbotModes[] = { "On key", "Auto" };

    static const char* kMaterialNames[] = {
        "None", "Matte", "Flat", "Glow", "Outlines", "Bloom",
        "Liquid", "Metallic", "Electric", "Distortion", "Hologram", "Pearl"
    };

    static const int kMaterialIds[] = {
        (int)Materials::Id::None,
        (int)Materials::Id::Matte,
        (int)Materials::Id::Flat,
        (int)Materials::Id::Glow,
        (int)Materials::Id::Outlines,
        (int)Materials::Id::Bloom,
        (int)Materials::Id::Liquid,
        (int)Materials::Id::Metallic,
        (int)Materials::Id::Electric,
        (int)Materials::Id::Distortion,
        (int)Materials::Id::Hologram,
        (int)Materials::Id::Pearl
    };

    static_assert(IM_ARRAYSIZE(kMaterialNames) == IM_ARRAYSIZE(kMaterialIds),
        "material names and ids must match");

    static const char* kChamsTargetNames[] = {
        "Enemy", "Team", "Local", "Local weapon", "Enemy ragdoll", "Team ragdoll", "Local ragdoll"
    };

    static const char* kGlowTargetNames[] = {
        "Enemy", "Team", "Local", "Enemy ragdoll", "Team ragdoll", "Local ragdoll"
    };

    static const char* kChamsLayerNames[] = { "Primary", "Secondary", "Overlay" };

    static const char* kItemGroupNames[] = { "Pistol", "SMG", "Rifle", "Shotgun", "Sniper", "Other" };
    static const char* kItemSectionNames[] = { "Chams", "Glow", "Overlay" };
    static const char* kWeatherTypeNames[] = { "Snow", "Rain", "Stars" };

    static const char* kHitboxNames[] = {
        "Head", "Neck", "Chest", "Stomach", "Pelvis", "Arms", "Legs"
    };

    static const char* kAimPriorityNames[] = { "Crosshair", "Lowest HP", "Distance" };

    static const char* kPeekModeNames[] = { "Toggle", "Hold" };

    static const char* kBarPositionNames[] = { "Left", "Top", "Bottom" };
    static const char* kNamePositionNames[] = { "Above", "Below" };
    static const char* kHealthStyleNames[] = { "Static", "Gradient" };

    static const char* kFlagNames[] = {
        "Money", "Armor", "Kit", "Scoped", "Defusing", "Flashed", "Ping", "Distance"
    };

    int GetMenuKey() { return g_menuKey; }
    void SetMenuKey(int key) { g_menuKey = key; }

    int GetUnloadKey() { return g_unloadKey; }
    void SetUnloadKey(int key) { g_unloadKey = key; }

    static void DrawHitboxDropdown(const char* id, uint32_t* hitboxes, const std::function<void(uint32_t)>& setter,
        const char* const* names = kHitboxNames, int count = 7) {
        constexpr float rowH = 30.0f;
        ImGui::PushID(id);

        ImVec2 pos = ImGui::GetCursorScreenPos();
        float avail = ImGui::GetContentRegionAvail().x;

        ImGui::InvisibleButton("##row", ImVec2(avail, rowH));
        bool clicked = ImGui::IsItemClicked();
        bool hovered = ImGui::IsItemHovered();

        ImDrawList* d = ImGui::GetWindowDrawList();
        if (hovered) {
            d->AddRectFilled(pos, ImVec2(pos.x + avail, pos.y + rowH),
                ImGui::GetColorU32(Style::ControlHover), Style::RoundingControl);
        }

        ImVec2 labelSize = ImGui::CalcTextSize("Hitboxes");
        d->AddText(ImVec2(pos.x + Style::RowInnerPad, pos.y + rowH * 0.5f - labelSize.y * 0.5f),
            ImGui::GetColorU32(Style::Text), "Hitboxes");

        char preview[128] = "";
        for (int i = 0; i < count; i++) {
            if (*hitboxes & (1u << i)) {
                if (preview[0]) strcat_s(preview, ", ");
                strcat_s(preview, names[i]);
            }
        }
        if (!preview[0]) strcpy_s(preview, "None");

        ImVec2 ts = ImGui::CalcTextSize(preview);
        d->AddText(ImVec2(pos.x + avail - ts.x - Style::RowInnerPad, pos.y + rowH * 0.5f - ts.y * 0.5f),
            ImGui::GetColorU32(Style::TextMuted), preview);

        if (clicked) ImGui::OpenPopup("##hb_popup");

        if (ImGui::BeginPopup("##hb_popup")) {
            for (int i = 0; i < count; i++) {
                bool on = (*hitboxes & (1u << i)) != 0;
                if (ImGui::Checkbox(names[i], &on)) {
                    if (on) *hitboxes |= (1u << i);
                    else    *hitboxes &= ~(1u << i);
                    if (*hitboxes == 0) *hitboxes = 1u << i;
                    if (setter) setter(*hitboxes);
                }
            }
            ImGui::EndPopup();
        }

        ImGui::PopID();
    }

    static void DrawSubTabBar(const char* const* names, int count, int* current) {
        ImGui::PushID(names);
        ImGui::Dummy(ImVec2(0, 2));
        for (int i = 0; i < count; i++) {
            Widgets::TopTab(names[i], current, i);
        }
        ImGui::NewLine();

        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float w = ImGui::GetContentRegionAvail().x;
        ImGui::GetWindowDrawList()->AddLine(
            ImVec2(p.x, p.y - 6.0f),
            ImVec2(p.x + w, p.y - 6.0f),
            ImGui::GetColorU32(Style::Separator), 1.0f);

        ImGui::Dummy(ImVec2(0, 8));
        ImGui::PopID();
    }

    static const char* kBindModeNames[] = { "Hold", "Toggle", "Always" };
    static const char* kLegitHitboxNames[] = { "Head", "Neck", "Chest", "Stomach", "Pelvis" };

    static Legit::GroupSettings* CurrentLegitGroup() {
        return Legit::GetGroup(g_legitGroup);
    }

    static void DrawLegitGroupBar() {
        ImGui::PushID("legit_groups");
        ImGui::Dummy(ImVec2(0, 2));
        for (int i = 0; i < Legit::Count; i++) {
            Widgets::TopTab(Legit::GroupName(i), &g_legitGroup, i);
        }
        ImGui::NewLine();
        ImGui::PopID();
    }

    static void DrawLegitMasterCard() {
        bool enabled = Legit::IsEnabled();

        Widgets::BeginCard("MASTER", 1);
        if (Widgets::Toggle("Legit bot", &enabled)) Legit::SetEnabled(enabled);
        Widgets::EndCard();
    }

    static void DrawAimCard() {
        Legit::GroupSettings* cfg = CurrentLegitGroup();
        if (!cfg) return;

        bool aimbot = cfg->aimbot;
        int key = cfg->aimbotKey;
        int mode = cfg->aimbotMode;
        float fov = cfg->fov;
        int smooth = cfg->smooth;
        bool teamCheck = cfg->teamCheck;
        bool visibleOnly = cfg->visibleOnly;

        Widgets::BeginCard("AIMBOT", 7);
        if (Widgets::Toggle("Enabled", &aimbot)) cfg->aimbot = aimbot;
        if (Widgets::Keybind("Aim key", &key)) cfg->aimbotKey = key;
        if (Widgets::Combo("Activation", &mode, kBindModeNames, IM_ARRAYSIZE(kBindModeNames))) cfg->aimbotMode = mode;
        if (Widgets::SliderFloat("FOV", &fov, 0.5f, 180.0f, "%.1f")) cfg->fov = fov;
        if (Widgets::SliderInt("Smooth", &smooth, 1, 30)) cfg->smooth = smooth;
        if (Widgets::Toggle("Team check", &teamCheck)) cfg->teamCheck = teamCheck;
        if (Widgets::Toggle("Visible only", &visibleOnly)) cfg->visibleOnly = visibleOnly;
        Widgets::EndCard();
    }

    static void DrawAimHumanizeCard() {
        Legit::GroupSettings* cfg = CurrentLegitGroup();
        if (!cfg) return;

        bool humanize = cfg->humanize;
        float amount = cfg->humanizeAmount;
        int rows = humanize ? 2 : 1;

        Widgets::BeginCard("HUMANIZE", rows);
        if (Widgets::Toggle("Enabled", &humanize)) cfg->humanize = humanize;
        if (humanize) {
            if (Widgets::SliderFloat("Amount", &amount, 0.0f, 1.0f, "%.2f")) cfg->humanizeAmount = amount;
        }
        Widgets::EndCard();
    }

    static void DrawSilentAimCard() {
        Legit::GroupSettings* cfg = CurrentLegitGroup();
        if (!cfg) return;

        bool silent = cfg->silentAim;
        float fov = cfg->silentFov;
        bool autoShoot = cfg->autoShoot;

        Widgets::BeginCard("SILENT AIM", 3);
        if (Widgets::Toggle("Enabled", &silent)) cfg->silentAim = silent;
        if (Widgets::SliderFloat("FOV", &fov, 0.5f, 180.0f, "%.1f")) cfg->silentFov = fov;
        if (Widgets::Toggle("Auto shoot", &autoShoot)) cfg->autoShoot = autoShoot;
        Widgets::EndCard();
    }

    static void DrawAimHitboxCard() {
        Legit::GroupSettings* cfg = CurrentLegitGroup();
        if (!cfg) return;

        uint32_t mask = (uint32_t)cfg->hitboxMask;
        bool multipoint = cfg->multipoint;
        float scale = cfg->multipointScale;
        int priority = cfg->priority;

        int rows = multipoint ? 4 : 3;
        Widgets::BeginCard("HITBOXES", rows);
        DrawHitboxDropdown("##legit_aim_hb", &mask, [cfg](uint32_t m) { cfg->hitboxMask = (int)m; },
            kLegitHitboxNames, Legit::kHitboxCount);
        if (Widgets::Toggle("Multipoint", &multipoint)) cfg->multipoint = multipoint;
        if (multipoint) {
            if (Widgets::SliderFloat("Multipoint scale", &scale, 0.0f, 100.0f, "%.0f%%")) cfg->multipointScale = scale;
        }
        if (Widgets::Combo("Priority", &priority, kAimPriorityNames, IM_ARRAYSIZE(kAimPriorityNames))) cfg->priority = priority;
        Widgets::EndCard();
    }

    static void DrawTriggerCard() {
        Legit::GroupSettings* cfg = CurrentLegitGroup();
        if (!cfg) return;

        bool enabled = cfg->triggerbot;
        int key = cfg->triggerKey;
        int mode = cfg->triggerMode;
        bool teamCheck = cfg->teamCheck;
        bool headOnly = cfg->triggerHeadOnly;

        Widgets::BeginCard("TRIGGERBOT", 5);
        if (Widgets::Toggle("Enabled", &enabled)) cfg->triggerbot = enabled;
        if (Widgets::Keybind("Trigger key", &key)) cfg->triggerKey = key;
        if (Widgets::Combo("Activation", &mode, kBindModeNames, IM_ARRAYSIZE(kBindModeNames))) cfg->triggerMode = mode;
        if (Widgets::Toggle("Team check", &teamCheck)) cfg->teamCheck = teamCheck;
        if (Widgets::Toggle("Head only", &headOnly)) cfg->triggerHeadOnly = headOnly;
        Widgets::EndCard();
    }

    static void DrawTriggerTimingCard() {
        Legit::GroupSettings* cfg = CurrentLegitGroup();
        if (!cfg) return;

        int delay = cfg->triggerDelay;
        int hitchance = cfg->triggerHitchance;

        Widgets::BeginCard("TIMING", 2);
        if (Widgets::SliderInt("Delay ms", &delay, 0, 1000)) cfg->triggerDelay = delay;
        if (Widgets::SliderInt("Hitchance", &hitchance, 0, 100)) cfg->triggerHitchance = hitchance;
        Widgets::EndCard();
    }

    static void DrawTriggerHitboxCard() {
        Legit::GroupSettings* cfg = CurrentLegitGroup();
        if (!cfg) return;

        uint32_t mask = (uint32_t)cfg->hitboxMask;

        Widgets::BeginCard("HITBOXES", 1);
        DrawHitboxDropdown("##legit_trig_hb", &mask, [cfg](uint32_t m) { cfg->hitboxMask = (int)m; },
            kLegitHitboxNames, Legit::kHitboxCount);
        Widgets::EndCard();
    }

    static void DrawTriggerAutowallCard() {
        Legit::GroupSettings* cfg = CurrentLegitGroup();
        if (!cfg) return;

        bool autowall = cfg->autowall;
        int minDamage = cfg->minDamage;

        Widgets::BeginCard("AUTOWALL", 2);
        if (Widgets::Toggle("Enabled", &autowall)) cfg->autowall = autowall;
        if (Widgets::SliderInt("Min damage", &minDamage, 1, 150)) cfg->minDamage = minDamage;
        Widgets::EndCard();
    }

    static void DrawTriggerSeedCard() {
        Legit::GroupSettings* cfg = CurrentLegitGroup();
        if (!cfg) return;

        bool seed = cfg->seedMode;

        Widgets::BeginCard("SEED", 1);
        if (Widgets::Toggle("Seed trigger", &seed)) cfg->seedMode = seed;
        Widgets::EndCard();
    }

    static void DrawAimSubTab() {
        const float totalW = ImGui::GetContentRegionAvail().x;
        const float gap = 10.0f;
        const float colW = (totalW - gap) * 0.5f;

        ImGui::BeginChild("##legit_aim_left", ImVec2(colW, 0), false,
            ImGuiWindowFlags_NoScrollWithMouse);
        Widgets::SmoothScroll();
        DrawAimCard();
        DrawAimHumanizeCard();
        DrawSilentAimCard();
        ImGui::EndChild();

        ImGui::SameLine(0, gap);

        ImGui::BeginChild("##legit_aim_right", ImVec2(colW, 0), false,
            ImGuiWindowFlags_NoScrollWithMouse);
        Widgets::SmoothScroll();
        DrawAimHitboxCard();
        ImGui::EndChild();
    }

    static void DrawTriggerSubTab() {
        const float totalW = ImGui::GetContentRegionAvail().x;
        const float gap = 10.0f;
        const float colW = (totalW - gap) * 0.5f;

        ImGui::BeginChild("##legit_trigger_left", ImVec2(colW, 0), false,
            ImGuiWindowFlags_NoScrollWithMouse);
        Widgets::SmoothScroll();
        DrawTriggerCard();
        DrawTriggerTimingCard();
        ImGui::EndChild();

        ImGui::SameLine(0, gap);

        ImGui::BeginChild("##legit_trigger_right", ImVec2(colW, 0), false,
            ImGuiWindowFlags_NoScrollWithMouse);
        Widgets::SmoothScroll();
        DrawTriggerHitboxCard();
        DrawTriggerAutowallCard();
        DrawTriggerSeedCard();
        ImGui::EndChild();
    }

    static void DrawCombatHeader() {
        DrawLegitGroupBar();
        DrawLegitMasterCard();
    }

    static void DrawChamsEditor(const char* id, const char* const* names, int count, int base,
        int* targetState, int* layerState)
    {
        DrawSubTabBar(names, count, targetState);

        const Chams::Target targetId = (Chams::Target)(base + *targetState);
        const Chams::Layer layerId = (Chams::Layer)*layerState;

        const float totalW = ImGui::GetContentRegionAvail().x;
        const float gap = 10.0f;
        const float colW = (totalW - gap) * 0.5f;

        ImGui::PushID(id);

        ImGui::BeginChild("chams_col_left", ImVec2(colW, 0), false,
            ImGuiWindowFlags_NoScrollWithMouse);
        Widgets::SmoothScroll();

        bool targetEnabled = Chams::IsTargetEnabled(targetId);

        Widgets::BeginCard("TARGET", 1);
        if (Widgets::Toggle("Enabled", &targetEnabled)) {
            Chams::SetTargetEnabled(targetId, targetEnabled);
        }
        Widgets::EndCard();

        ImGui::EndChild();

        ImGui::SameLine(0, gap);

        ImGui::BeginChild("chams_col_right", ImVec2(colW, 0), false,
            ImGuiWindowFlags_NoScrollWithMouse);
        Widgets::SmoothScroll();

        DrawSubTabBar(kChamsLayerNames, IM_ARRAYSIZE(kChamsLayerNames), layerState);

        bool layerEnabled = Chams::IsLayerEnabled(targetId, layerId);
        int material = Chams::GetLayerMaterial(targetId, layerId);
        bool occluded = Chams::IsLayerOccluded(targetId, layerId);
        float color[4];
        memcpy(color, Chams::GetLayerColor(targetId, layerId), sizeof(color));

        if (material < 0 || material >= (int)Materials::Id::Count) material = 0;

        int materialChoice = 0;
        for (int i = 0; i < IM_ARRAYSIZE(kMaterialIds); i++) {
            if (kMaterialIds[i] == material) {
                materialChoice = i;
                break;
            }
        }

        Widgets::BeginCard("LAYER", 4);

        if (Widgets::Toggle("Enabled", &layerEnabled)) {
            Chams::SetLayerEnabled(targetId, layerId, layerEnabled);
        }
        if (Widgets::Combo("Material", &materialChoice, kMaterialNames, IM_ARRAYSIZE(kMaterialNames))) {
            Chams::SetLayerMaterial(targetId, layerId, kMaterialIds[materialChoice]);
        }
        if (Widgets::Toggle("Occluded", &occluded)) {
            Chams::SetLayerOccluded(targetId, layerId, occluded);
        }
        if (Widgets::ColorPicker("Color", color)) {
            Chams::SetLayerColor(targetId, layerId, color);
        }

        Widgets::EndCard();

        ImGui::EndChild();

        ImGui::PopID();
    }

    static void DrawChamsCard() {
        static int target = 0;
        static int layer = 0;
        DrawChamsEditor("chams", kChamsTargetNames, IM_ARRAYSIZE(kChamsTargetNames), 0, &target, &layer);
    }

    static void DrawGlowEditor(const char* id, const char* const* names, int count, int base,
        int* targetState)
    {
        DrawSubTabBar(names, count, targetState);

        const Glow::Target targetId = (Glow::Target)(base + *targetState);
        bool enabled = Glow::IsEnabled(targetId);
        float color[4];
        memcpy(color, Glow::GetColor(targetId), sizeof(color));

        const float totalW = ImGui::GetContentRegionAvail().x;
        const float gap = 10.0f;
        const float colW = (totalW - gap) * 0.5f;

        ImGui::PushID(id);

        ImGui::BeginChild("glow_col_left", ImVec2(colW, 0), false,
            ImGuiWindowFlags_NoScrollWithMouse);
        Widgets::SmoothScroll();

        Widgets::BeginCard("GLOW", 1);
        if (Widgets::Toggle("Enabled", &enabled)) {
            Glow::SetEnabled(targetId, enabled);
        }
        Widgets::EndCard();

        ImGui::EndChild();

        ImGui::SameLine(0, gap);

        ImGui::BeginChild("glow_col_right", ImVec2(colW, 0), false,
            ImGuiWindowFlags_NoScrollWithMouse);
        Widgets::SmoothScroll();

        Widgets::BeginCard("COLOR", 1);
        if (Widgets::ColorPicker("Color", color)) {
            Glow::SetColor(targetId, color);
        }
        Widgets::EndCard();

        ImGui::EndChild();

        ImGui::PopID();
    }

    static void DrawGlowCard() {
        static int target = 0;
        DrawGlowEditor("glow", kGlowTargetNames, IM_ARRAYSIZE(kGlowTargetNames), 0, &target);
    }

    static void DrawItemOverlayCard() {
        bool enabled = Esp::IsItemOverlayEnabled();
        bool text = Esp::IsItemOverlayText();
        bool distance = Esp::IsItemOverlayDistance();
        float maxDistance = Esp::GetItemOverlayMaxDistance();
        float color[4];
        memcpy(color, Esp::GetItemOverlayColor(), sizeof(color));

        int rows = 3;
        if (enabled) rows += 2;

        Widgets::BeginCard("ITEM OVERLAY", rows);

        if (Widgets::Toggle("Enabled", &enabled)) {
            Esp::SetItemOverlayEnabled(enabled);
        }
        if (Widgets::Toggle("Name", &text)) {
            Esp::SetItemOverlayText(text);
        }
        if (Widgets::Toggle("Distance", &distance)) {
            Esp::SetItemOverlayDistance(distance);
        }
        if (enabled) {
            if (Widgets::SliderFloat("Max distance", &maxDistance, 0.0f, 100.0f, "%.0fm")) {
                Esp::SetItemOverlayMaxDistance(maxDistance);
            }
            if (Widgets::ColorPicker("Color", color)) {
                Esp::SetItemOverlayColor(color);
            }
        }

        Widgets::EndCard();
    }

    static void DrawSpectatorListCard() {
        bool enabled = Esp::IsSpectatorListEnabled();
        float color[4];
        memcpy(color, Esp::GetSpectatorListColor(), sizeof(color));

        Widgets::BeginCard("SPECTATOR LIST", 2);

        if (Widgets::Toggle("Enabled", &enabled)) {
            Esp::SetSpectatorListEnabled(enabled);
        }
        if (Widgets::ColorPicker("Color", color)) {
            Esp::SetSpectatorListColor(color);
        }

        Widgets::EndCard();
    }

    static void DrawItemsTab() {
        static int section = 0;
        static int chamsGroup = 0;
        static int chamsLayer = 0;
        static int glowGroup = 0;

        DrawSubTabBar(kItemSectionNames, IM_ARRAYSIZE(kItemSectionNames), &section);

        if (section == 0) {
            DrawChamsEditor("item_chams", kItemGroupNames, IM_ARRAYSIZE(kItemGroupNames),
                (int)Chams::Target::ItemPistol, &chamsGroup, &chamsLayer);
        }
        else if (section == 1) {
            DrawGlowEditor("item_glow", kItemGroupNames, IM_ARRAYSIZE(kItemGroupNames),
                (int)Glow::Target::ItemPistol, &glowGroup);
        }
        else {
            const float totalW = ImGui::GetContentRegionAvail().x;
            const float gap = 10.0f;
            const float colW = (totalW - gap) * 0.5f;

            ImGui::BeginChild("##item_overlay_col_left", ImVec2(colW, 0), false,
                ImGuiWindowFlags_NoScrollWithMouse);
            Widgets::SmoothScroll();
            DrawItemOverlayCard();
            ImGui::EndChild();
        }
    }

    static void DrawEspCard() {
        bool espEnabled = Esp::IsEnabled();
        bool espTeamCheck = Esp::IsTeamCheck();

        Widgets::BeginCard("GENERAL", 2);
        if (Widgets::Toggle("Enabled", &espEnabled)) {
            Esp::SetEnabled(espEnabled);
        }
        if (Widgets::Toggle("Team check", &espTeamCheck)) {
            Esp::SetTeamCheck(espTeamCheck);
        }
        Widgets::EndCard();
    }

    static void DrawSkeletonCard() {
        bool enabled = Esp::IsSkeletonEnabled();
        float color[4];
        float occludedColor[4];
        memcpy(color, Esp::GetSkeletonColor(), sizeof(color));
        memcpy(occludedColor, Esp::GetSkeletonOccludedColor(), sizeof(occludedColor));
        float thickness = Esp::GetSkeletonThickness();
        bool debug = Esp::IsSkeletonDebug();

        int rows = 3;
        if (enabled) rows += 2;

        Widgets::BeginCard("SKELETON", rows);

        if (Widgets::Toggle("Enabled", &enabled)) {
            Esp::SetSkeletonEnabled(enabled);
        }
        if (Widgets::ColorPicker("Visible color", color)) {
            Esp::SetSkeletonColor(color);
        }
        if (Widgets::ColorPicker("Occluded color", occludedColor)) {
            Esp::SetSkeletonOccludedColor(occludedColor);
        }
        if (enabled) {
            if (Widgets::SliderFloat("Thickness", &thickness, 0.5f, 5.0f, "%.1f")) {
                Esp::SetSkeletonThickness(thickness);
            }
            if (Widgets::Toggle("Debug bones", &debug)) {
                Esp::SetSkeletonDebug(debug);
            }
        }

        Widgets::EndCard();
    }

    static void DrawEspBoxCard() {
        bool boxEnabled = Esp::IsBoxEnabled();
        int boxStyle = Esp::GetBoxStyle();
        bool boxFill = Esp::IsBoxFillEnabled();
        bool boxOutline = Esp::IsBoxOutlineEnabled();
        float cornerLen = Esp::GetBoxCornerLength();
        float visibleColor[4];
        float occludedColor[4];
        float fillColor[4];
        memcpy(visibleColor, Esp::GetBoxVisibleColor(), sizeof(visibleColor));
        memcpy(occludedColor, Esp::GetBoxOccludedColor(), sizeof(occludedColor));
        memcpy(fillColor, Esp::GetBoxFillColor(), sizeof(fillColor));

        int rows = 6;
        if (boxStyle == 1) rows++;
        if (boxFill) rows++;

        Widgets::BeginCard("BOX", rows);

        if (Widgets::Toggle("Box", &boxEnabled)) {
            Esp::SetBoxEnabled(boxEnabled);
        }

        const char* styles[] = { "Full", "Corner" };
        if (Widgets::Combo("Style", &boxStyle, styles, IM_ARRAYSIZE(styles))) {
            Esp::SetBoxStyle(boxStyle);
        }

        if (Widgets::Toggle("Outline", &boxOutline)) {
            Esp::SetBoxOutlineEnabled(boxOutline);
        }

        if (boxStyle == 1) {
            if (Widgets::SliderFloat("Corner length", &cornerLen, 1.0f, 30.0f, "%.0f")) {
                Esp::SetBoxCornerLength(cornerLen);
            }
        }

        if (Widgets::Toggle("Fill", &boxFill)) {
            Esp::SetBoxFillEnabled(boxFill);
        }

        if (boxFill) {
            if (Widgets::ColorPicker("Fill color", fillColor)) {
                Esp::SetBoxFillColor(fillColor);
            }
        }

        if (Widgets::ColorPicker("Visible color", visibleColor)) {
            Esp::SetBoxVisibleColor(visibleColor);
        }
        if (Widgets::ColorPicker("Occluded color", occludedColor)) {
            Esp::SetBoxOccludedColor(occludedColor);
        }

        Widgets::EndCard();
    }

    static void DrawEspWeaponCard() {
        bool enabled = Esp::IsWeaponEnabled();
        float color[4];
        float occludedColor[4];
        memcpy(color, Esp::GetWeaponColor(), sizeof(color));
        memcpy(occludedColor, Esp::GetWeaponOccludedColor(), sizeof(occludedColor));

        Widgets::BeginCard("WEAPON", 4);

        if (Widgets::Toggle("Enabled", &enabled)) {
            Esp::SetWeaponEnabled(enabled);
        }
        static const char* const kWeaponModes[] = { "Names", "Icons", "Icon + name" };
        int mode = Esp::GetWeaponIconMode();
        if (Widgets::Combo("Display", &mode, kWeaponModes, 3)) {
            Esp::SetWeaponIconMode(mode);
        }
        if (Widgets::ColorPicker("Visible color", color)) {
            Esp::SetWeaponColor(color);
        }
        if (Widgets::ColorPicker("Occluded color", occludedColor)) {
            Esp::SetWeaponOccludedColor(occludedColor);
        }

        Widgets::EndCard();
    }

    static void DrawEspFlagsCard() {
        bool enabled = Esp::IsFlagsEnabled();
        uint32_t flags = Esp::GetFlags();

        Widgets::BeginCard("FLAGS", 2);

        if (Widgets::Toggle("Enabled", &enabled)) {
            Esp::SetFlagsEnabled(enabled);
        }

        constexpr float rowH = 30.0f;
        ImGui::PushID("esp_flags");
        ImVec2 pos = ImGui::GetCursorScreenPos();
        float avail = ImGui::GetContentRegionAvail().x;

        ImGui::InvisibleButton("##row", ImVec2(avail, rowH));
        bool clicked = ImGui::IsItemClicked();
        bool hovered = ImGui::IsItemHovered();

        ImDrawList* d = ImGui::GetWindowDrawList();
        if (hovered) {
            d->AddRectFilled(pos, ImVec2(pos.x + avail, pos.y + rowH),
                ImGui::GetColorU32(Style::ControlHover), Style::RoundingControl);
        }

        ImVec2 labelSize = ImGui::CalcTextSize("Flags");
        d->AddText(ImVec2(pos.x + Style::RowInnerPad, pos.y + rowH * 0.5f - labelSize.y * 0.5f),
            ImGui::GetColorU32(Style::Text), "Flags");

        char preview[128] = "";
        for (int i = 0; i < IM_ARRAYSIZE(kFlagNames); i++) {
            if (flags & (1u << i)) {
                if (preview[0]) strcat_s(preview, ", ");
                strcat_s(preview, kFlagNames[i]);
            }
        }
        if (!preview[0]) strcpy_s(preview, "None");

        ImVec2 ts = ImGui::CalcTextSize(preview);
        d->AddText(ImVec2(pos.x + avail - ts.x - Style::RowInnerPad, pos.y + rowH * 0.5f - ts.y * 0.5f),
            ImGui::GetColorU32(Style::TextMuted), preview);

        if (clicked) ImGui::OpenPopup("##flags_popup");

        if (ImGui::BeginPopup("##flags_popup")) {
            for (int i = 0; i < IM_ARRAYSIZE(kFlagNames); i++) {
                bool on = (flags & (1u << i)) != 0;
                if (ImGui::Checkbox(kFlagNames[i], &on)) {
                    Esp::SetFlag(i, on);
                    flags = Esp::GetFlags();
                }
            }
            ImGui::EndPopup();
        }

        ImGui::PopID();
        Widgets::EndCard();
    }

    static void DrawEspOofCard() {
        bool enabled = Esp::IsOofEnabled();
        float radiusX = Esp::GetOofRadiusX();
        float radiusY = Esp::GetOofRadiusY();
        float width = Esp::GetOofWidth();
        float height = Esp::GetOofHeight();
        float visibleColor[4];
        float occludedColor[4];
        memcpy(visibleColor, Esp::GetOofVisibleColor(), sizeof(visibleColor));
        memcpy(occludedColor, Esp::GetOofOccludedColor(), sizeof(occludedColor));

        Widgets::BeginCard("OFFSCREEN", 7);

        if (Widgets::Toggle("Enabled", &enabled)) {
            Esp::SetOofEnabled(enabled);
        }
        if (Widgets::SliderFloat("Radius X", &radiusX, 50.0f, 800.0f, "%.0f")) {
            Esp::SetOofRadiusX(radiusX);
        }
        if (Widgets::SliderFloat("Radius Y", &radiusY, 50.0f, 800.0f, "%.0f")) {
            Esp::SetOofRadiusY(radiusY);
        }
        if (Widgets::SliderFloat("Width", &width, 4.0f, 80.0f, "%.0f")) {
            Esp::SetOofWidth(width);
        }
        if (Widgets::SliderFloat("Height", &height, 4.0f, 80.0f, "%.0f")) {
            Esp::SetOofHeight(height);
        }
        if (Widgets::ColorPicker("Visible color", visibleColor)) {
            Esp::SetOofVisibleColor(visibleColor);
        }
        if (Widgets::ColorPicker("Occluded color", occludedColor)) {
            Esp::SetOofOccludedColor(occludedColor);
        }

        Widgets::EndCard();
    }

    static void DrawEspSubTab() {
        const float totalW = ImGui::GetContentRegionAvail().x;
        const float gap = 10.0f;
        const float colW = (totalW - gap) * 0.5f;

        ImGui::BeginChild("##esp_col_left", ImVec2(colW, 0), false,
            ImGuiWindowFlags_NoScrollWithMouse);
        Widgets::SmoothScroll();
        DrawEspCard();
        DrawEspWeaponCard();
        DrawSkeletonCard();
        ImGui::EndChild();

        ImGui::SameLine(0, gap);

        ImGui::BeginChild("##esp_col_right", ImVec2(colW, 0), false,
            ImGuiWindowFlags_NoScrollWithMouse);
        Widgets::SmoothScroll();
        DrawEspBoxCard();
        DrawEspFlagsCard();
        DrawEspOofCard();
        ImGui::EndChild();
    }

    static void DrawEspHealthCard() {
        bool enabled = Esp::IsHealthEnabled();
        int position = Esp::GetHealthPosition();
        int style = Esp::GetHealthStyle();
        bool showValue = Esp::IsHealthShowValue();
        float thickness = Esp::GetHealthThickness();

        float color[4];
        float lowColor[4];
        float highColor[4];
        memcpy(color, Esp::GetHealthColor(), sizeof(color));
        memcpy(lowColor, Esp::GetHealthLowColor(), sizeof(lowColor));
        memcpy(highColor, Esp::GetHealthHighColor(), sizeof(highColor));

        int rows = 4;
        rows += (style == 0) ? 1 : 2;
        rows += 1;

        Widgets::BeginCard("HEALTH", rows);

        if (Widgets::Toggle("Enabled", &enabled)) {
            Esp::SetHealthEnabled(enabled);
        }
        if (Widgets::Combo("Position", &position, kBarPositionNames, IM_ARRAYSIZE(kBarPositionNames))) {
            Esp::SetHealthPosition(position);
        }
        if (Widgets::Combo("Style", &style, kHealthStyleNames, IM_ARRAYSIZE(kHealthStyleNames))) {
            Esp::SetHealthStyle(style);
        }
        if (style == 0) {
            if (Widgets::ColorPicker("Color", color)) {
                Esp::SetHealthColor(color);
            }
        }
        else {
            if (Widgets::ColorPicker("Low color", lowColor)) {
                Esp::SetHealthLowColor(lowColor);
            }
            if (Widgets::ColorPicker("High color", highColor)) {
                Esp::SetHealthHighColor(highColor);
            }
        }
        if (Widgets::Toggle("Show value", &showValue)) {
            Esp::SetHealthShowValue(showValue);
        }
        if (Widgets::SliderFloat("Thickness", &thickness, 1.0f, 6.0f, "%.0f")) {
            Esp::SetHealthThickness(thickness);
        }

        Widgets::EndCard();
    }

    static void DrawRadarCard() {
        bool enabled = Radar::IsEnabled();

        Widgets::BeginCard("RADAR", 1);
        if (Widgets::Toggle("Reveal enemies", &enabled)) {
            Radar::SetEnabled(enabled);
        }
        Widgets::EndCard();
    }

    static void DrawEspAmmoCard() {
        bool enabled = Esp::IsAmmoEnabled();
        int position = Esp::GetAmmoPosition();
        bool showValue = Esp::IsAmmoShowValue();
        float thickness = Esp::GetAmmoThickness();

        float color[4];
        memcpy(color, Esp::GetAmmoColor(), sizeof(color));

        Widgets::BeginCard("AMMO", 5);

        if (Widgets::Toggle("Enabled", &enabled)) {
            Esp::SetAmmoEnabled(enabled);
        }
        if (Widgets::Combo("Position", &position, kBarPositionNames, IM_ARRAYSIZE(kBarPositionNames))) {
            Esp::SetAmmoPosition(position);
        }
        if (Widgets::ColorPicker("Color", color)) {
            Esp::SetAmmoColor(color);
        }
        if (Widgets::Toggle("Show value", &showValue)) {
            Esp::SetAmmoShowValue(showValue);
        }
        if (Widgets::SliderFloat("Thickness", &thickness, 1.0f, 6.0f, "%.0f")) {
            Esp::SetAmmoThickness(thickness);
        }

        Widgets::EndCard();
    }

    static void DrawEspNameCard() {
        bool enabled = Esp::IsNameEnabled();
        int position = Esp::GetNamePosition();

        float color[4];
        float occludedColor[4];
        memcpy(color, Esp::GetNameColor(), sizeof(color));
        memcpy(occludedColor, Esp::GetNameOccludedColor(), sizeof(occludedColor));

        Widgets::BeginCard("NAME", 4);

        if (Widgets::Toggle("Enabled", &enabled)) {
            Esp::SetNameEnabled(enabled);
        }
        if (Widgets::Combo("Position", &position, kNamePositionNames, IM_ARRAYSIZE(kNamePositionNames))) {
            Esp::SetNamePosition(position);
        }
        if (Widgets::ColorPicker("Visible color", color)) {
            Esp::SetNameColor(color);
        }
        if (Widgets::ColorPicker("Occluded color", occludedColor)) {
            Esp::SetNameOccludedColor(occludedColor);
        }

        Widgets::EndCard();
    }

    static void DrawSpotifyCard() {
        bool enabled = Spotify::IsEnabled();
        bool showArtist = Spotify::IsShowArtist();
        bool showProgress = Spotify::IsShowProgress();
        bool showTime = Spotify::IsShowTime();
        float background = Spotify::GetBackgroundOpacity();
        float radius = Spotify::GetCornerRadius();
        float accent[4];
        memcpy(accent, Spotify::GetAccentColor(), sizeof(accent));

        Widgets::BeginCard("SPOTIFY", 7);

        if (Widgets::Toggle("Enabled", &enabled)) {
            Spotify::SetEnabled(enabled);
        }
        if (Widgets::Toggle("Show artist", &showArtist)) {
            Spotify::SetShowArtist(showArtist);
        }
        if (Widgets::Toggle("Show progress", &showProgress)) {
            Spotify::SetShowProgress(showProgress);
        }
        if (Widgets::Toggle("Show time", &showTime)) {
            Spotify::SetShowTime(showTime);
        }
        if (Widgets::ColorPicker("Accent", accent)) {
            Spotify::SetAccentColor(accent);
        }
        if (Widgets::SliderFloat("Background", &background, 0.0f, 1.0f, "%.2f")) {
            Spotify::SetBackgroundOpacity(background);
        }
        if (Widgets::SliderFloat("Rounding", &radius, 0.0f, 16.0f, "%.0f")) {
            Spotify::SetCornerRadius(radius);
        }

        Widgets::EndCard();
    }

    static void DrawInfoSubTab() {
        const float totalW = ImGui::GetContentRegionAvail().x;
        const float gap = 10.0f;
        const float colW = (totalW - gap) * 0.5f;

        ImGui::BeginChild("##info_col_left", ImVec2(colW, 0), false,
            ImGuiWindowFlags_NoScrollWithMouse);
        Widgets::SmoothScroll();
        DrawEspHealthCard();
        DrawSpectatorListCard();
        ImGui::EndChild();

        ImGui::SameLine(0, gap);

        ImGui::BeginChild("##info_col_right", ImVec2(colW, 0), false,
            ImGuiWindowFlags_NoScrollWithMouse);
        Widgets::SmoothScroll();
        DrawEspAmmoCard();
        DrawEspNameCard();
        ImGui::EndChild();
    }

    static void DrawBacktrackCard() {
        bool enabled = Backtrack::IsEnabled();
        bool teamCheck = Backtrack::IsTeamCheck();
        float visibleColor[4];
        float occludedColor[4];
        memcpy(visibleColor, Backtrack::GetVisibleColor(), sizeof(visibleColor));
        memcpy(occludedColor, Backtrack::GetOccludedColor(), sizeof(occludedColor));
        float thickness = Backtrack::GetThickness();
        int maxTicks = Lagcomp::GetMaxTicks();

        Widgets::BeginCard("BACKTRACK", 6);

        if (Widgets::Toggle("Enabled", &enabled)) {
            Backtrack::SetEnabled(enabled);
        }
        if (Widgets::Toggle("Team check", &teamCheck)) {
            Backtrack::SetTeamCheck(teamCheck);
        }
        if (Widgets::SliderInt("Max ticks", &maxTicks, 1, 16)) {
            Lagcomp::SetMaxTicks(maxTicks);
        }
        if (Widgets::ColorPicker("Visible color", visibleColor)) {
            Backtrack::SetVisibleColor(visibleColor);
        }
        if (Widgets::ColorPicker("Occluded color", occludedColor)) {
            Backtrack::SetOccludedColor(occludedColor);
        }
        if (Widgets::SliderFloat("Thickness", &thickness, 0.5f, 5.0f, "%.1f")) {
            Backtrack::SetThickness(thickness);
        }

        Widgets::EndCard();
    }

    static void DrawBacktrackSubTab() {
        const float totalW = ImGui::GetContentRegionAvail().x;
        const float gap = 10.0f;
        const float colW = (totalW - gap) * 0.5f;

        ImGui::BeginChild("##backtrack_col_left", ImVec2(colW, 0), false,
            ImGuiWindowFlags_NoScrollWithMouse);
        Widgets::SmoothScroll();
        DrawBacktrackCard();
        ImGui::EndChild();
    }

    static void DrawRemovalsCard() {
        bool flash = Removals::IsFlashEnabled();
        bool smoke = Removals::IsSmokeEnabled();

        Widgets::BeginCard("REMOVALS", 2);
        if (Widgets::Toggle("Remove flash", &flash)) {
            Removals::SetFlashEnabled(flash);
        }
        if (Widgets::Toggle("Remove smoke", &smoke)) {
            Removals::SetSmokeEnabled(smoke);
        }
        Widgets::EndCard();
    }

    static void DrawFogCard() {
        bool enabled = World::IsFogEnabled();
        float density = World::GetFogDensity();
        float anisotropy = World::GetFogAnisotropy();
        float drawDistance = World::GetFogDrawDistance();
        float color[4];
        memcpy(color, World::GetFogColor(), sizeof(color));

        Widgets::BeginCard("FOG", 5);

        if (Widgets::Toggle("Enabled", &enabled)) {
            World::SetFogEnabled(enabled);
        }
        if (Widgets::SliderFloat("Density", &density, 0.0f, 1.0f, "%.2f")) {
            World::SetFogDensity(density);
        }
        if (Widgets::SliderFloat("Anisotropy", &anisotropy, 0.0f, 1.0f, "%.2f")) {
            World::SetFogAnisotropy(anisotropy);
        }
        if (Widgets::SliderFloat("Draw distance", &drawDistance, 100.0f, 20000.0f, "%.0f")) {
            World::SetFogDrawDistance(drawDistance);
        }
        if (Widgets::ColorPicker("Color", color)) {
            World::SetFogColor(color);
        }

        Widgets::EndCard();
    }

    static void DrawBloomCard() {
        bool enabled = World::IsBloomEnabled();
        float value = World::GetBloomValue();

        Widgets::BeginCard("BLOOM", 2);
        if (Widgets::Toggle("Enabled", &enabled)) {
            World::SetBloomEnabled(enabled);
        }
        if (Widgets::SliderFloat("Value", &value, 0.0f, 3.0f, "%.2f")) {
            World::SetBloomValue(value);
        }
        Widgets::EndCard();
    }

    static void DrawGammaCard() {
        bool enabled = World::IsGammaEnabled();
        float value = World::GetGammaValue();

        Widgets::BeginCard("GAMMA", 2);
        if (Widgets::Toggle("Enabled", &enabled)) {
            World::SetGammaEnabled(enabled);
        }
        if (Widgets::SliderFloat("Value", &value, 0.0f, 5.0f, "%.2f")) {
            World::SetGammaValue(value);
        }
        Widgets::EndCard();
    }

    static void DrawDofCard() {
        bool enabled = World::IsDofEnabled();
        float nearBlurry = World::GetDofNearBlurry();
        float nearCrisp = World::GetDofNearCrisp();
        float farCrisp = World::GetDofFarCrisp();
        float farBlurry = World::GetDofFarBlurry();

        Widgets::BeginCard("DEPTH OF FIELD", 5);
        if (Widgets::Toggle("Enabled", &enabled)) {
            World::SetDofEnabled(enabled);
        }
        if (Widgets::SliderFloat("Near blurry", &nearBlurry, 0.0f, 200.0f, "%.0f")) {
            World::SetDofNearBlurry(nearBlurry);
        }
        if (Widgets::SliderFloat("Near crisp", &nearCrisp, 0.0f, 500.0f, "%.0f")) {
            World::SetDofNearCrisp(nearCrisp);
        }
        if (Widgets::SliderFloat("Far crisp", &farCrisp, 0.0f, 5000.0f, "%.0f")) {
            World::SetDofFarCrisp(farCrisp);
        }
        if (Widgets::SliderFloat("Far blurry", &farBlurry, 0.0f, 10000.0f, "%.0f")) {
            World::SetDofFarBlurry(farBlurry);
        }
        Widgets::EndCard();
    }

    static void DrawTracerCard() {
        bool enabled = Effects::IsTracerEnabled();
        float color[4];
        memcpy(color, Effects::GetTracerColor(), sizeof(color));
        float duration = Effects::GetTracerDuration();

        int rows = 1;
        if (enabled) rows += 2;

        Widgets::BeginCard("BULLET TRACERS", rows);
        if (Widgets::Toggle("Enabled", &enabled)) {
            Effects::SetTracerEnabled(enabled);
        }
        if (enabled) {
            if (Widgets::ColorPicker("Color", color)) {
                Effects::SetTracerColor(color);
            }
            if (Widgets::SliderFloat("Duration", &duration, 0.1f, 2.0f, "%.2f")) {
                Effects::SetTracerDuration(duration);
            }
        }
        Widgets::EndCard();
    }

    static void DrawDeathEffectCard() {
        bool enabled = Effects::IsDeathEffectEnabled();
        float color[4];
        memcpy(color, Effects::GetDeathEffectColor(), sizeof(color));

        int rows = 1;
        if (enabled) rows += 1;

        Widgets::BeginCard("DEATH EFFECT", rows);
        if (Widgets::Toggle("Enabled", &enabled)) {
            Effects::SetDeathEffectEnabled(enabled);
        }
        if (enabled) {
            if (Widgets::ColorPicker("Color", color)) {
                Effects::SetDeathEffectColor(color);
            }
        }
        Widgets::EndCard();
    }

    static void DrawWeatherCard() {
        bool weather = World::IsWeatherEnabled();
        int weatherType = World::GetWeatherType();
        float weatherColor[4];
        memcpy(weatherColor, World::GetWeatherColor(), sizeof(weatherColor));

        bool wetness = World::IsWetnessEnabled();
        float wetnessDensity = World::GetWetnessDensity();
        float wetnessSpeed = World::GetWetnessSpeed();
        bool wind = World::IsWindEnabled();
        float windStrength = World::GetWindStrength();
        float windDirection = World::GetWindDirection();
        float windTurbulence = World::GetWindTurbulence();

        int rows = 1;
        if (weather) rows += 2;
        if (weatherType < 0 || weatherType >= IM_ARRAYSIZE(kWeatherTypeNames)) weatherType = 0;

        rows += 1;
        if (wetness) rows += 2;
        rows += 1;
        if (wind) rows += 3;

        Widgets::BeginCard("WEATHER", rows);

        if (Widgets::Toggle("Particles", &weather)) {
            World::SetWeatherEnabled(weather);
        }
        if (weather) {
            if (Widgets::Combo("Type", &weatherType, kWeatherTypeNames, IM_ARRAYSIZE(kWeatherTypeNames))) {
                World::SetWeatherType(weatherType);
            }
            if (Widgets::ColorPicker("Color", weatherColor)) {
                World::SetWeatherColor(weatherColor);
            }
        }

        if (Widgets::Toggle("Wetness", &wetness)) {
            World::SetWetnessEnabled(wetness);
        }
        if (wetness) {
            if (Widgets::SliderFloat("Wetness density", &wetnessDensity, 0.0f, 5.0f, "%.2f")) {
                World::SetWetnessDensity(wetnessDensity);
            }
            if (Widgets::SliderFloat("Wetness speed", &wetnessSpeed, 0.0f, 3.0f, "%.2f")) {
                World::SetWetnessSpeed(wetnessSpeed);
            }
        }

        if (Widgets::Toggle("Wind", &wind)) {
            World::SetWindEnabled(wind);
        }
        if (wind) {
            if (Widgets::SliderFloat("Wind strength", &windStrength, 0.0f, 20.0f, "%.2f")) {
                World::SetWindStrength(windStrength);
            }
            if (Widgets::SliderFloat("Wind direction", &windDirection, 0.0f, 360.0f, "%.0f")) {
                World::SetWindDirection(windDirection);
            }
            if (Widgets::SliderFloat("Wind turbulence", &windTurbulence, 0.0f, 10.0f, "%.2f")) {
                World::SetWindTurbulence(windTurbulence);
            }
        }

        Widgets::EndCard();
    }

    static void DrawWorldEffectsTab() {
        const float totalW = ImGui::GetContentRegionAvail().x;
        const float gap = 10.0f;
        const float colW = (totalW - gap) * 0.5f;

        ImGui::BeginChild("##world_col_left", ImVec2(colW, 0), false,
            ImGuiWindowFlags_NoScrollWithMouse);
        Widgets::SmoothScroll();

        bool enabled = Skybox::IsEnabled();
        int sel = Skybox::GetSelectedIndex();
        const auto& entries = Skybox::GetEntries();

        std::vector<const char*> names;
        names.reserve(entries.size());
        for (const auto& e : entries) names.push_back(e.name.c_str());

        Widgets::BeginCard("SKYBOX", 2);
        if (Widgets::Toggle("Custom skybox", &enabled)) {
            Skybox::SetEnabled(enabled);
        }
        if (!names.empty()) {
            if (Widgets::Combo("Sky", &sel, names.data(), (int)names.size())) {
                Skybox::SetSelectedIndex(sel);
            }
        }
        Widgets::EndCard();

        DrawFogCard();
        DrawBloomCard();
        DrawGammaCard();
        ImGui::EndChild();

        ImGui::SameLine(0, gap);

        ImGui::BeginChild("##world_col_right", ImVec2(colW, 0), false,
            ImGuiWindowFlags_NoScrollWithMouse);
        Widgets::SmoothScroll();

        DrawDofCard();
        DrawWeatherCard();
        DrawTracerCard();
        DrawDeathEffectCard();
        DrawRemovalsCard();
        ImGui::EndChild();
    }

    static void DrawFovCircleCard() {
        bool enabled = Esp::IsFovCircleEnabled();
        float color[4];
        memcpy(color, Esp::GetFovCircleColor(), sizeof(color));
        float fov = Legit::GetActiveFov();

        Widgets::BeginCard("FOV CIRCLE", 3);
        if (Widgets::Toggle("Enabled", &enabled)) {
            Esp::SetFovCircleEnabled(enabled);
        }
        {
            char fovText[32];
            snprintf(fovText, sizeof(fovText), "%.1f (aim fov)", fov);

            const float rowH = Style::RowHeight;
            const float textH = ImGui::GetTextLineHeight();
            const ImVec2 pos = ImGui::GetCursorScreenPos();
            ImGui::Dummy(ImVec2(0.0f, rowH));
            ImGui::GetWindowDrawList()->AddText(
                ImVec2(pos.x + Style::RowInnerPad, pos.y + rowH * 0.5f - textH * 0.5f),
                ImGui::GetColorU32(Style::TextMuted), fovText);
        }
        if (Widgets::ColorPicker("Color", color)) {
            Esp::SetFovCircleColor(color);
        }
        Widgets::EndCard();
    }

    static void DrawPenetrationCrosshairCard() {
        bool enabled = PenCrosshair::IsEnabled();
        float opacity = PenCrosshair::GetOpacity();
        float penetrable[4];
        float blocked[4];
        PenCrosshair::GetPenetrableColor(penetrable);
        PenCrosshair::GetBlockedColor(blocked);

        Widgets::BeginCard("PENETRATION CROSSHAIR", 4);
        if (Widgets::Toggle("Enabled", &enabled)) {
            PenCrosshair::SetEnabled(enabled);
        }
        if (Widgets::SliderFloat("Opacity", &opacity, 0.0f, 1.0f, "%.2f")) {
            PenCrosshair::SetOpacity(opacity);
        }
        if (Widgets::ColorPicker("Penetrable", penetrable)) {
            PenCrosshair::SetPenetrableColor(penetrable);
        }
        if (Widgets::ColorPicker("Blocked", blocked)) {
            PenCrosshair::SetBlockedColor(blocked);
        }
        Widgets::EndCard();
    }

    static void DrawBombTimerCard() {
        bool enabled = BombTimer::IsEnabled();
        bool defuse = BombTimer::IsDefuseEnabled();
        bool site = BombTimer::IsSiteEnabled();
        bool hud = BombTimer::IsHudEnabled();
        float scale = BombTimer::GetScale();
        float color[4];
        float defuseColor[4];
        memcpy(color, BombTimer::GetColor(), sizeof(color));
        memcpy(defuseColor, BombTimer::GetDefuseColor(), sizeof(defuseColor));

        int rows = 6;
        if (defuse) rows += 1;

        Widgets::BeginCard("BOMB TIMER", rows);

        if (Widgets::Toggle("Enabled", &enabled)) {
            BombTimer::SetEnabled(enabled);
        }
        if (Widgets::Toggle("Screen HUD", &hud)) {
            BombTimer::SetHudEnabled(hud);
        }
        if (Widgets::Toggle("Defuse timer", &defuse)) {
            BombTimer::SetDefuseEnabled(defuse);
        }
        if (Widgets::Toggle("Show site", &site)) {
            BombTimer::SetSiteEnabled(site);
        }
        if (Widgets::SliderFloat("Text size", &scale, 0.5f, 3.0f, "%.2f")) {
            BombTimer::SetScale(scale);
        }
        if (Widgets::ColorPicker("Color", color)) {
            BombTimer::SetColor(color);
        }
        if (defuse) {
            if (Widgets::ColorPicker("Defuse color", defuseColor)) {
                BombTimer::SetDefuseColor(defuseColor);
            }
        }

        Widgets::EndCard();
    }

    static void DrawThirdPersonCard() {
        bool enabled = ThirdPerson::IsEnabled();
        int key = ThirdPerson::GetKey();
        float distance = ThirdPerson::GetDistance();

        Widgets::BeginCard("THIRD PERSON", 3);

        if (Widgets::Toggle("Enabled", &enabled)) {
            ThirdPerson::SetEnabled(enabled);
        }
        if (Widgets::Keybind("Toggle key", &key)) {
            ThirdPerson::SetKey(key);
        }
        if (Widgets::SliderFloat("Distance", &distance, 40.0f, 300.0f, "%.0f")) {
            ThirdPerson::SetDistance(distance);
        }

        Widgets::EndCard();
    }

    static void DrawQuickPeekCard() {
        bool enabled = Movement::IsQuickPeek();
        int mode = Movement::GetQuickPeekMode();
        int key = Movement::GetQuickPeekKey();
        float color[4];
        memcpy(color, Movement::GetQuickPeekColor(), sizeof(color));

        Widgets::BeginCard("QUICK PEEK", 4);

        if (Widgets::Toggle("Enabled", &enabled)) {
            Movement::SetQuickPeek(enabled);
        }
        if (Widgets::Combo("Activation", &mode, kPeekModeNames, IM_ARRAYSIZE(kPeekModeNames))) {
            Movement::SetQuickPeekMode(mode);
        }
        if (Widgets::Keybind("Peek key", &key)) {
            Movement::SetQuickPeekKey(key);
        }
        if (Widgets::ColorPicker("Marker color", color)) {
            Movement::SetQuickPeekColor(color);
        }

        Widgets::EndCard();
    }

    static void DrawMiscContent() {
        const float totalW = ImGui::GetContentRegionAvail().x;
        const float gap = 10.0f;
        const float colW = (totalW - gap) * 0.5f;

        ImGui::BeginChild("##misc_col_left", ImVec2(colW, 0), false,
            ImGuiWindowFlags_NoScrollWithMouse);
        Widgets::SmoothScroll();

        DrawQuickPeekCard();
        DrawThirdPersonCard();
        DrawRadarCard();

        ImGui::EndChild();

        ImGui::SameLine(0, gap);

        ImGui::BeginChild("##misc_col_right", ImVec2(colW, 0), false,
            ImGuiWindowFlags_NoScrollWithMouse);
        Widgets::SmoothScroll();

        DrawBombTimerCard();
        DrawFovCircleCard();
        DrawPenetrationCrosshairCard();
        DrawSpotifyCard();

        ImGui::EndChild();
    }

    static void DrawDoliBindRows(const char* keyLabel, const char* modeLabel, Doli::Bind& b) {
        int key = b.key;
        if (Widgets::Keybind(keyLabel, &key)) b.key = key;
        int mode = b.mode;
        if (Widgets::Combo(modeLabel, &mode, kDoliBindModes, IM_ARRAYSIZE(kDoliBindModes))) b.mode = mode;
    }

    static bool DrawDoliColorRow(const char* label, int col[4]) {
        float c[4] = { col[0] / 255.0f, col[1] / 255.0f, col[2] / 255.0f, col[3] / 255.0f };
        if (Widgets::ColorPicker(label, c)) {
            for (int i = 0; i < 4; ++i) col[i] = (int)(c[i] * 255.0f + 0.5f);
            return true;
        }
        return false;
    }

    static void DrawSlowwalkCard() {
        auto* mx = MovementExtras::Get();
        if (!mx) return;

        Widgets::BeginCard("SLOW WALK", 3);
        Widgets::Toggle("Enabled", &mx->slowwalk);
        Widgets::Keybind("Key", &mx->slowwalkKey);
        Widgets::SliderInt("Speed", &mx->slowwalkSpeed, 1, 100);
        Widgets::EndCard();
    }

    static void DrawEdgeStopCard() {
        auto* mx = MovementExtras::Get();
        if (!mx) return;

        Widgets::BeginCard("EDGE STOP", 2);
        Widgets::Toggle("Enabled", &mx->edgestop);
        Widgets::Keybind("Key", &mx->edgestopKey);
        Widgets::EndCard();
    }

    static void DrawDuckPeekCard() {
        auto* mx = MovementExtras::Get();
        if (!mx) return;

        Widgets::BeginCard("DUCK PEEK", 1);
        Widgets::Toggle("Always crouch", &mx->duckpeek);
        Widgets::EndCard();
    }

    static void DrawMovementCoreCard() {
        Doli::Settings& s = Doli::settings();

        Widgets::BeginCard("MOVEMENT", 7);
        Widgets::Toggle("Master switch", &s.master);
        Widgets::Toggle("Bunny hop", &s.bhop);
        DrawDoliBindRows("Bhop key", "Bhop mode", s.bhopBind);
        Widgets::Toggle("Auto strafe", &s.autostrafe);
        DrawDoliBindRows("Strafe key", "Strafe mode", s.strafeBind);
        Widgets::EndCard();
    }

    static void DrawQuickStopCard() {
        Doli::Settings& s = Doli::settings();

        Widgets::BeginCard("QUICK STOP", 3);
        Widgets::Toggle("Enabled", &s.quickstop);
        DrawDoliBindRows("Key", "Mode", s.quickstopBind);
        Widgets::EndCard();
    }

    static void DrawMoonwalkCard() {
        Doli::Settings& s = Doli::settings();

        Widgets::BeginCard("MOONWALK", 3);
        Widgets::Toggle("Enabled", &s.moonwalk);
        DrawDoliBindRows("Key", "Mode", s.moonwalkBind);
        Widgets::EndCard();
    }

    static void DrawFastLadderCard() {
        Doli::Settings& s = Doli::settings();

        Widgets::BeginCard("FAST LADDER", 3);
        Widgets::Toggle("Enabled", &s.fastladder);
        DrawDoliBindRows("Key", "Mode", s.fastladderBind);
        Widgets::EndCard();
    }

    static void DrawJumpbugCard() {
        Doli::Settings& s = Doli::settings();

        Widgets::BeginCard("JUMP BUG", 3);
        Widgets::Toggle("Enabled", &s.jumpbug);
        DrawDoliBindRows("Key", "Mode", s.jumpbugBind);
        Widgets::EndCard();
    }

    static void DrawEdgejumpCard() {
        Doli::Settings& s = Doli::settings();

        Widgets::BeginCard("EDGE JUMP", 4);
        Widgets::Toggle("Enabled", &s.edgejump);
        Widgets::Toggle("Safety", &s.edgejump_safety);
        DrawDoliBindRows("Key", "Mode", s.edgejumpBind);
        Widgets::EndCard();
    }

    static void DrawDoliPixelSurfCard() {
        Doli::Settings& s = Doli::settings();

        Widgets::BeginCard("PIXEL SURF", 11);
        Widgets::Toggle("Enabled", &s.pixelsurf);
        Widgets::Combo("Method", &s.pixelsurf_method, kPixelSurfMethods, IM_ARRAYSIZE(kPixelSurfMethods));
        Widgets::Toggle("Silent", &s.pixelsurf_silent);
        Widgets::Toggle("Fast fall", &s.pixelsurf_fast_fall);
        Widgets::Toggle("Free yaw", &s.pixelsurf_free_yaw);
        Widgets::Toggle("Assist", &s.pixelsurf_assist);
        Widgets::SliderInt("FOV", &s.pixelsurf_fov, 0, 180);
        Widgets::Toggle("Accelerate", &s.pixelsurf_accel);
        DrawDoliBindRows("Key", "Mode", s.pixelsurfBind);
        Widgets::Toggle("Chat feedback", &s.chatPixelsurf);
        Widgets::EndCard();
    }

    static void DrawDoliEdgeBugCard() {
        Doli::Settings& s = Doli::settings();

        Widgets::BeginCard("EDGE BUG", 14);
        Widgets::Toggle("Enabled", &s.edgebug);
        Widgets::Combo("Method", &s.edgebug_method, kEdgeBugMethods, IM_ARRAYSIZE(kEdgeBugMethods));
        Widgets::SliderInt("Ticks", &s.edgebug_ticks, 1, 64);
        Widgets::Toggle("Only velocity", &s.edgebug_only_velocity);
        Widgets::Toggle("Lock camera", &s.edgebug_lock_camera);
        Widgets::Toggle("Draw path", &s.edgebug_draw_path);
        DrawDoliColorRow("Path color", s.edgebug_path_color);
        Widgets::SliderInt("Assist chance", &s.edgebug_assist_chance, 0, 100);
        Widgets::Toggle("Chat feedback", &s.chatEdgebug);
        Widgets::Toggle("Hit sound", &s.ebSound);
        Widgets::Combo("Sound", &s.ebSoundType, Doli::Feedback::kSoundNames, Doli::Feedback::kSoundCount);
        Widgets::SliderInt("Volume", &s.ebSoundVolume, 0, 100);
        DrawDoliBindRows("Key", "Mode", s.edgebugBind);
        Widgets::EndCard();
    }

    static void DrawDoliJumpStylesCard() {
        Doli::Settings& s = Doli::settings();

        Widgets::BeginCard("JUMP STYLES", 14);
        Widgets::Toggle("Mini jump", &s.minijump);
        DrawDoliBindRows("Mini key", "Mini mode", s.minijumpBind);
        Widgets::Toggle("Long jump", &s.longjump);
        DrawDoliBindRows("Long key", "Long mode", s.longjumpBind);
        Widgets::Toggle("Long jump adaptive", &s.longjump_adaptive);
        Widgets::Toggle("Stop on let go", &s.longjump_stop_let_go);
        Widgets::Toggle("Stop on land", &s.longjump_stop_landed);
        Widgets::Toggle("Stop on time", &s.longjump_stop_time);
        Widgets::SliderFloat("Adaptive time", &s.longjump_adaptive_time, 0.05f, 2.0f, "%.2f");
        Widgets::Toggle("Crouch hop", &s.crouchhop);
        DrawDoliBindRows("Crouch key", "Crouch mode", s.crouchhopBind);
        Widgets::EndCard();
    }

    static void DrawDoliBlockbotCard() {
        Doli::Settings& s = Doli::settings();

        Widgets::BeginCard("BLOCK BOT", 8);
        Widgets::Toggle("Enabled", &s.blockbot);
        Widgets::Combo("Bot mode", &s.blockbot_mode, kBlockbotModes, IM_ARRAYSIZE(kBlockbotModes));
        Widgets::Toggle("Auto jump", &s.blockbot_autojump);
        Widgets::Toggle("Draw", &s.blockbot_draw);
        DrawDoliColorRow("Color", s.blockbot_color);
        DrawDoliColorRow("Head color", s.blockbot_head_color);
        DrawDoliBindRows("Key", "Mode", s.blockbotBind);
        Widgets::EndCard();
    }

    static void DrawDoliOverlayCards() {
        auto& ind = Doli::Indicators::indicatorsSettings();
        Widgets::BeginCard("INDICATORS", 7);
        Widgets::Toggle("Enabled", &ind.enabled);
        Widgets::SliderFloat("Spacing", &ind.spacing, 10.0f, 60.0f, "%.0f");
        Widgets::SliderFloat("Fade", &ind.fade, 0.05f, 1.5f, "%.2f");
        Widgets::SliderFloat("Alpha", &ind.alpha, 0.0f, 1.0f, "%.2f");
        Widgets::SliderFloat("Duration", &ind.duration, 0.2f, 5.0f, "%.2f");
        Widgets::SliderInt("Font size", &ind.fontSize, 10, 48);
        {
            float c[4] = { ind.colorR / 255.0f, ind.colorG / 255.0f, ind.colorB / 255.0f, 1.0f };
            if (Widgets::ColorPicker("Tag color", c)) {
                ind.colorR = (int)(c[0] * 255.0f + 0.5f);
                ind.colorG = (int)(c[1] * 255.0f + 0.5f);
                ind.colorB = (int)(c[2] * 255.0f + 0.5f);
            }
        }
        Widgets::EndCard();

        auto& vh = Doli::velocityHudSettings();
        Widgets::BeginCard("VELOCITY HUD", 5);
        Widgets::Toggle("Enabled", &vh.enabled);
        Widgets::Toggle("Show vertical", &vh.showVz);
        Widgets::Toggle("Opaque", &vh.opaque);
        Widgets::SliderInt("Size", &vh.size, 10, 48);
        Widgets::SliderFloat("Alpha", &vh.alpha, 0.0f, 1.0f, "%.2f");
        Widgets::EndCard();

        Widgets::BeginCard("PIXEL FINDER", 2);
        Widgets::Toggle("Enabled", &Doli::pixelFinderEnabled());
        {
            auto& pc = Doli::pixelFinderColor();
            int col[4] = { pc.r, pc.g, pc.b, pc.a };
            if (DrawDoliColorRow("Color", col)) {
                pc.r = col[0]; pc.g = col[1]; pc.b = col[2]; pc.a = col[3];
            }
        }
        Widgets::EndCard();

        auto& fb = Doli::Feedback::feedbackSettings();
        Widgets::BeginCard("HIT FEEDBACK", 8);
        Widgets::Toggle("Sounds", &fb.soundEnabled);
        Widgets::Toggle("Hit sound", &fb.hitSound);
        Widgets::Toggle("Edge sound", &fb.edgeSound);
        Widgets::Toggle("Chat lines", &fb.chatEnabled);
        Widgets::Combo("Hit sound type", &fb.hitSoundType, Doli::Feedback::kSoundNames, Doli::Feedback::kSoundCount);
        Widgets::Combo("Edge sound type", &fb.edgeSoundType, Doli::Feedback::kSoundNames, Doli::Feedback::kSoundCount);
        Widgets::SliderFloat("Hit volume", &fb.hitVolume, 0.0f, 100.0f, "%.0f");
        Widgets::SliderFloat("Edge volume", &fb.edgeVolume, 0.0f, 100.0f, "%.0f");
        Widgets::EndCard();
    }

    static void DrawMovementTab() {
        const float totalW = ImGui::GetContentRegionAvail().x;
        const float gap = 10.0f;
        const float colW = (totalW - gap) * 0.5f;

        ImGui::BeginChild("##move_col_left", ImVec2(colW, 0), false,
            ImGuiWindowFlags_NoScrollWithMouse);
        Widgets::SmoothScroll();
        Widgets::SectionHeader("ESSENTIALS");
        DrawMovementCoreCard();
        DrawQuickStopCard();
        DrawSlowwalkCard();
        Widgets::SectionHeader("POSITIONING");
        DrawMoonwalkCard();
        DrawFastLadderCard();
        DrawEdgeStopCard();
        Widgets::SectionHeader("PEEK");
        DrawQuickPeekCard();
        DrawDuckPeekCard();
        Widgets::SectionHeader("OVERLAYS");
        DrawDoliOverlayCards();
        ImGui::EndChild();

        ImGui::SameLine(0, gap);

        ImGui::BeginChild("##move_col_right", ImVec2(colW, 0), false,
            ImGuiWindowFlags_NoScrollWithMouse);
        Widgets::SmoothScroll();
        Widgets::SectionHeader("JUMPING");
        DrawJumpbugCard();
        DrawEdgejumpCard();
        DrawDoliJumpStylesCard();
        Widgets::SectionHeader("PRECISION");
        DrawDoliPixelSurfCard();
        DrawDoliEdgeBugCard();
        Widgets::SectionHeader("ASSISTS");
        DrawDoliBlockbotCard();
        ImGui::EndChild();
    }

    static void PushCompactFieldStyle();
    static void PopCompactFieldStyle();

    static ImU32 RarityColor(int rarity) {
        static const ImU32 kColors[7] = {
            IM_COL32(176, 195, 217, 255),
            IM_COL32(94, 152, 217, 255),
            IM_COL32(75, 105, 255, 255),
            IM_COL32(136, 71, 255, 255),
            IM_COL32(211, 44, 230, 255),
            IM_COL32(235, 75, 75, 255),
            IM_COL32(228, 174, 57, 255)
        };
        if (rarity < 0) rarity = 0;
        if (rarity > 6) rarity = 6;
        return kColors[rarity];
    }

    static bool ChipButton(const char* label, bool active, float width) {
        ImGui::PushID(label);
        const ImVec2 pos = ImGui::GetCursorScreenPos();
        const ImVec2 size(width, 26.0f);
        ImGui::InvisibleButton("##chip", size);

        const bool hovered = ImGui::IsItemHovered();
        const bool clicked = ImGui::IsItemClicked();
        ImDrawList* draw = ImGui::GetWindowDrawList();

        const ImU32 background = active
            ? ImGui::GetColorU32(ImVec4(Style::Accent.x, Style::Accent.y, Style::Accent.z, 0.88f))
            : ImGui::GetColorU32(ImVec4(1.0f, 1.0f, 1.0f, hovered ? 0.10f : 0.045f));

        draw->AddRectFilled(pos, ImVec2(pos.x + size.x, pos.y + size.y), background, 5.0f);

        const ImU32 textColor = active
            ? IM_COL32(16, 16, 20, 255)
            : ImGui::GetColorU32(Style::TextMuted);

        const ImVec2 textSize = ImGui::CalcTextSize(label);
        draw->AddText(
            ImVec2(pos.x + (size.x - textSize.x) * 0.5f, pos.y + (size.y - textSize.y) * 0.5f),
            textColor, label);

        ImGui::PopID();
        return clicked;
    }

    static void ClippedText(ImDrawList* draw, ImVec2 pos, float maxWidth, ImU32 color, const char* text) {
        if (!text || !text[0]) return;
        if (ImGui::CalcTextSize(text).x <= maxWidth) {
            draw->AddText(pos, color, text);
            return;
        }

        char buf[128];
        size_t length = strlen(text);
        if (length > sizeof(buf) - 4) length = sizeof(buf) - 4;
        memcpy(buf, text, length);
        buf[length] = 0;

        while (length > 3) {
            length--;
            buf[length] = 0;
            char probe[140];
            snprintf(probe, sizeof(probe), "%s...", buf);
            if (ImGui::CalcTextSize(probe).x <= maxWidth) {
                draw->AddText(pos, color, probe);
                return;
            }
        }

        draw->AddText(pos, color, buf);
    }

    static bool ContainsNoCase(const char* haystack, const char* needle) {
        if (!needle || !needle[0]) return true;
        if (!haystack) return false;

        const size_t needleLen = strlen(needle);
        for (const char* p = haystack; *p; p++) {
            size_t i = 0;
            while (i < needleLen && p[i]) {
                char a = p[i];
                char b = needle[i];
                if (a >= 'A' && a <= 'Z') a = (char)(a + 32);
                if (b >= 'A' && b <= 'Z') b = (char)(b + 32);
                if (a != b) break;
                i++;
            }
            if (i == needleLen) return true;
        }
        return false;
    }

    static void* WeaponEntryPreview(int weaponIndex, const Skins::Entry& entry) {
        if (weaponIndex < 0 || weaponIndex >= SkinCatalog::WeaponCount()) {
            return nullptr;
        }

        const SkinCatalog::Weapon& weapon = SkinCatalog::WeaponAt(weaponIndex);
        const int def = (weapon.defIndex == 500 && entry.model > 0) ? entry.model : weapon.defIndex;
        if (def <= 0) return nullptr;

        if (entry.kit > 0) {
            void* preview = SkinPreview::TextureFor(def, entry.kit);
            if (preview) return preview;
        }

        return SkinPreview::BaseTextureFor(def);
    }

    static bool InventoryCard(const char* id, const char* title, const char* subtitle,
        ImU32 accent, bool selected, float width, float height, void* preview = nullptr) {
        ImGui::PushID(id);

        const ImVec2 pos = ImGui::GetCursorScreenPos();
        ImGui::InvisibleButton("##card", ImVec2(width, height));

        const bool hovered = ImGui::IsItemHovered();
        const bool clicked = ImGui::IsItemClicked();
        ImDrawList* draw = ImGui::GetWindowDrawList();

        const float rounding = 6.0f;
        const ImVec4 accentF = ImGui::ColorConvertU32ToFloat4(accent);

        draw->AddRectFilled(pos, ImVec2(pos.x + width, pos.y + height),
            ImGui::GetColorU32(ImVec4(1.0f, 1.0f, 1.0f, hovered ? 0.075f : 0.035f)), rounding);

        const ImU32 top = ImGui::GetColorU32(ImVec4(accentF.x, accentF.y, accentF.z, hovered ? 0.30f : 0.16f));
        const ImU32 bottom = ImGui::GetColorU32(ImVec4(accentF.x, accentF.y, accentF.z, 0.02f));
        draw->AddRectFilledMultiColor(pos, ImVec2(pos.x + width, pos.y + height * 0.72f),
            top, top, bottom, bottom);

        const float textBlock = 36.0f;
        const float regionH = height - textBlock;

        if (preview) {
            const float pad = 5.0f;
            const float availW = width - pad * 2.0f;
            const float availH = regionH - pad * 2.0f;

            float imgW = availW;
            float imgH = imgW * 0.75f;
            if (imgH > availH) {
                imgH = availH;
                imgW = imgH / 0.75f;
            }

            const ImVec2 imgMin(pos.x + (width - imgW) * 0.5f, pos.y + (regionH - imgH) * 0.5f);
            draw->AddImage((ImTextureID)(intptr_t)preview, imgMin,
                ImVec2(imgMin.x + imgW, imgMin.y + imgH));
        }

        draw->AddRectFilled(ImVec2(pos.x + 7.0f, pos.y + regionH),
            ImVec2(pos.x + width - 7.0f, pos.y + regionH + 2.0f), accent);

        const ImU32 titleColor = ImGui::GetColorU32(hovered ? Style::Text : Style::TextMuted);
        ClippedText(draw, ImVec2(pos.x + 7.0f, pos.y + regionH + 6.0f),
            width - 14.0f, titleColor, title);

        if (subtitle && subtitle[0]) {
            const ImU32 subtitleColor = ImGui::GetColorU32(Style::TextDim);
            ClippedText(draw, ImVec2(pos.x + 7.0f, pos.y + regionH + 19.0f),
                width - 14.0f, subtitleColor, subtitle);
        }

        if (selected) {
            draw->AddRect(pos, ImVec2(pos.x + width, pos.y + height),
                ImGui::GetColorU32(Style::Accent), rounding, 0, 1.6f);
        }

        ImGui::PopID();
        return clicked;
    }

static void DrawPanelFrame() {
        const ImVec2 p = ImGui::GetWindowPos();
        const ImVec2 s = ImGui::GetWindowSize();
        ImGui::GetWindowDrawList()->AddRect(
            ImVec2(p.x + 0.5f, p.y + 0.5f), ImVec2(p.x + s.x - 0.5f, p.y + s.y - 0.5f),
            ImGui::GetColorU32(ImVec4(Style::Border.x, Style::Border.y, Style::Border.z, 0.55f)),
            Style::RoundingSm, 0, 1.0f);
    }

    static void DrawFittedImage(ImDrawList* draw, void* texture, ImVec2 areaMin, ImVec2 areaSize) {
        if (!texture || areaSize.x <= 0.0f || areaSize.y <= 0.0f) return;

        float width = areaSize.x;
        float height = width * 0.75f;
        if (height > areaSize.y) {
            height = areaSize.y;
            width = height / 0.75f;
        }

        const ImVec2 min(areaMin.x + (areaSize.x - width) * 0.5f,
            areaMin.y + (areaSize.y - height) * 0.5f);
        draw->AddImage((ImTextureID)(intptr_t)texture, min, ImVec2(min.x + width, min.y + height));
    }

    static bool MiniCard(const char* id, const char* label, const char* value,
        ImU32 accent, void* preview, float width, float height) {
        ImGui::PushID(id);

        const ImVec2 pos = ImGui::GetCursorScreenPos();
        ImGui::InvisibleButton("##mini", ImVec2(width, height));

        const bool hovered = ImGui::IsItemHovered();
        const bool clicked = ImGui::IsItemClicked();
        ImDrawList* draw = ImGui::GetWindowDrawList();

        draw->AddRectFilled(pos, ImVec2(pos.x + width, pos.y + height),
            ImGui::GetColorU32(ImVec4(1.0f, 1.0f, 1.0f, hovered ? 0.075f : 0.035f)), 6.0f);
        draw->AddRect(pos, ImVec2(pos.x + width, pos.y + height),
            ImGui::GetColorU32(ImVec4(Style::Border.x, Style::Border.y, Style::Border.z, 0.45f)), 6.0f);

        const float thumb = height - 14.0f;
        const ImVec2 thumbMin(pos.x + 7.0f, pos.y + 7.0f);
        draw->AddRectFilled(thumbMin, ImVec2(thumbMin.x + thumb, thumbMin.y + thumb),
            ImGui::GetColorU32(ImVec4(0.0f, 0.0f, 0.0f, 0.28f)), 4.0f);
        DrawFittedImage(draw, preview, thumbMin, ImVec2(thumb, thumb));

        draw->AddRectFilled(ImVec2(pos.x + 2.0f, pos.y + 10.0f),
            ImVec2(pos.x + 4.0f, pos.y + height - 10.0f), accent);

        const float textX = thumbMin.x + thumb + 9.0f;
        const float textW = pos.x + width - textX - 8.0f;
        draw->AddText(ImGui::GetFont(), 11.0f, ImVec2(textX, pos.y + 9.0f),
            ImGui::GetColorU32(Style::TextDim), label);
        ClippedText(draw, ImVec2(textX, pos.y + height * 0.5f - 3.0f), textW,
            ImGui::GetColorU32(hovered ? Style::Text : Style::TextMuted), value);

        ImGui::PopID();
        return clicked;
    }

    static void DrawSkinPreviewBlock(void* preview, float width) {
        const float height = floorf(width * 0.75f);
        const ImVec2 pos = ImGui::GetCursorScreenPos();
        ImDrawList* draw = ImGui::GetWindowDrawList();

        draw->AddRectFilled(pos, ImVec2(pos.x + width, pos.y + height),
            ImGui::GetColorU32(ImVec4(0.0f, 0.0f, 0.0f, 0.22f)), 5.0f);
        DrawFittedImage(draw, preview, pos, ImVec2(width, height));

        ImGui::Dummy(ImVec2(width, height));
    }

    static void DrawWrappedLabel(const char* text, ImU32 color, float width) {
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(color));
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + width);
        ImGui::TextUnformatted(text);
        ImGui::PopTextWrapPos();
        ImGui::PopStyleColor();
    }

    static const char* WhiteBaseTexturePath(int team) {
        return team == Agents::kTeamCT
            ? "panorama/images/econ/characters/customplayer_ctm_sas_png.vtex_c"
            : "panorama/images/econ/characters/customplayer_tm_phoenix_png.vtex_c";
    }

    static void DrawWeaponDetail(int weaponIndex, int team, float width) {
        if (weaponIndex < 0 || weaponIndex >= SkinCatalog::WeaponCount()) {
            Widgets::TextMuted("select a skin to see its details");
            return;
        }

        const SkinCatalog::Weapon& weapon = SkinCatalog::WeaponAt(weaponIndex);
        Skins::Entry entry = Skins::GetEntry(weaponIndex, team);
        const bool isKnife = weaponIndex == SkinCatalog::FindWeapon(500);

        ImGui::PushFont(Style::Medium());
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + width);
        ImGui::TextUnformatted(weapon.name);
        ImGui::PopTextWrapPos();
        ImGui::PopFont();

        ImGui::Dummy(ImVec2(0, 4));
        DrawSkinPreviewBlock(WeaponEntryPreview(weaponIndex, entry), width);
        ImGui::Dummy(ImVec2(0, 6));

        ImU32 finishColor = ImGui::GetColorU32(Style::TextDim);
        const char* finishName = "no finish selected";
        if (entry.kit > 0) {
            const int kitIndex = SkinCatalog::FindKit(weaponIndex, entry.kit);
            if (kitIndex >= 0) {
                const SkinCatalog::Kit& kit = SkinCatalog::KitAt(weaponIndex, kitIndex);
                finishName = kit.name;
                finishColor = RarityColor(kit.rarity);
            }
            else {
                finishName = "unknown finish";
                finishColor = ImGui::GetColorU32(Style::Accent);
            }
        }
        DrawWrappedLabel(finishName, finishColor, width);

        if (isKnife) {
            const KnifeCatalog::Model* model = KnifeCatalog::Find(entry.model);
            DrawWrappedLabel(model ? model->name : "Default knife",
                ImGui::GetColorU32(Style::TextMuted), width);
        }

        Widgets::SectionHeader("FINISH");
        if (Widgets::SliderFloat("Wear", &entry.wear, 0.0f, 1.0f, "%.4f")) {
            Skins::SetWear(weaponIndex, team, entry.wear);
        }
        if (Widgets::InputIntRow("Pattern", &entry.seed, 0, 1000)) {
            Skins::SetSeed(weaponIndex, team, entry.seed);
        }
    }

    static void DrawGloveDetail(int gloveIndex, int team, float width) {
        const int baseDef = team == Gloves::kTeamCT ? 5029 : 5028;
        const Gloves::Entry entry = Gloves::GetEntry(team);
        const GloveCatalog::Glove* glove = gloveIndex >= 0 ? &GloveCatalog::At(gloveIndex) : nullptr;

        ImGui::PushFont(Style::Medium());
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + width);
        ImGui::TextUnformatted(glove ? glove->name : "No gloves");
        ImGui::PopTextWrapPos();
        ImGui::PopFont();

        void* preview = nullptr;
        if (glove) {
            if (entry.kit > 0) preview = SkinPreview::TextureFor(glove->defIndex, entry.kit);
            if (!preview && GloveCatalog::KitCount(gloveIndex) > 0) {
                preview = SkinPreview::TextureFor(glove->defIndex, GloveCatalog::KitAt(gloveIndex, 0).id);
            }
        }
        if (!preview) preview = SkinPreview::BaseTextureFor(baseDef);

        ImGui::Dummy(ImVec2(0, 4));
        DrawSkinPreviewBlock(preview, width);
        ImGui::Dummy(ImVec2(0, 6));

        ImU32 finishColor = ImGui::GetColorU32(Style::TextDim);
        const char* finishName = glove ? "default finish" : "default arms";
        if (glove && entry.kit > 0) {
            const int kitIndex = GloveCatalog::FindKit(gloveIndex, entry.kit);
            if (kitIndex >= 0) {
                const GloveCatalog::Kit& kit = GloveCatalog::KitAt(gloveIndex, kitIndex);
                finishName = kit.name;
                finishColor = RarityColor(kit.rarity);
            }
        }
        DrawWrappedLabel(finishName, finishColor, width);

        Widgets::SectionHeader("FINISH");
        Gloves::Entry mutableEntry = entry;
        if (Widgets::SliderFloat("Wear", &mutableEntry.wear, 0.0f, 1.0f, "%.4f")) {
            Gloves::SetWear(team, mutableEntry.wear);
        }
        if (Widgets::InputIntRow("Pattern", &mutableEntry.seed, 0, 1000)) {
            Gloves::SetSeed(team, mutableEntry.seed);
        }
    }

    static void DrawAgentDetail(int team, float width) {
        const int def = Agents::GetDef(team);
        const int agentIndex = AgentCatalog::Find(def);

        const AgentCatalog::Agent* agent = agentIndex >= 0 ? &AgentCatalog::At(agentIndex) : nullptr;
        ImGui::PushFont(Style::Medium());
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + width);
        ImGui::TextUnformatted(agent ? agent->name : "Default agent");
        ImGui::PopTextWrapPos();
        ImGui::PopFont();

        void* preview = agent ? SkinPreview::TextureByPath(agent->preview)
            : SkinPreview::TextureByPath(WhiteBaseTexturePath(team));

        ImGui::Dummy(ImVec2(0, 4));
        DrawSkinPreviewBlock(preview, width);
        ImGui::Dummy(ImVec2(0, 6));

        DrawWrappedLabel(agent ? "custom model" : "default model",
            ImGui::GetColorU32(Style::TextDim), width);

        Widgets::SectionHeader("MODEL");
        Widgets::TextMuted("click the portrait to change");
        Widgets::TextMuted("agents apply on your next spawn");
    }

    enum SkinsView {
        ViewWeapons = 0,
        ViewFinishes,
        ViewKnifeModels,
        ViewGloves,
        ViewGloveFinishes,
        ViewAgents
    };

    static float GridCardHeight(float cardWidth) {
        const float height = floorf(cardWidth * 0.92f);
        return height < 102.0f ? 102.0f : height;
    }

    static void DrawSkinsTab() {
        static int team = 2;
        static int view = ViewWeapons;
        static int weaponSel = -1;
        static char weaponSearch[64] = "";
        static char finishSearch[64] = "";
        static char agentSearch[64] = "";

        const float contentWidth = ImGui::GetContentRegionAvail().x;
        const int previousTeam = team;

        const ImVec2 rowAnchor = ImGui::GetCursorScreenPos();
        const float rowRight = rowAnchor.x + contentWidth;
        const float searchWidth = 170.0f;

        if (ChipButton("T", team == 2, 46.0f)) team = 2;
        ImGui::SameLine(0, 6.0f);
        if (ChipButton("CT", team == 3, 46.0f)) team = 3;

        char* searchBuffer = weaponSearch;
        const char* searchHint = "search weapons...";
        if (view == ViewWeapons) {
            searchBuffer = weaponSearch;
            searchHint = "search weapons...";
        }
        else if (view == ViewAgents) {
            searchBuffer = agentSearch;
            searchHint = "search agents...";
        }
        else if (view == ViewGloves) {
            searchBuffer = finishSearch;
            searchHint = "search gloves...";
        }
        else if (view == ViewKnifeModels) {
            searchBuffer = finishSearch;
            searchHint = "search knife models...";
        }
        else {
            searchBuffer = finishSearch;
            searchHint = "search finishes...";
        }

        PushCompactFieldStyle();
        const float fieldHeight = ImGui::GetFrameHeight();
        ImGui::SetCursorScreenPos(ImVec2(rowRight - searchWidth,
            rowAnchor.y + (26.0f - fieldHeight) * 0.5f));
        ImGui::SetNextItemWidth(searchWidth);
        ImGui::InputTextWithHint("##skin_search", searchHint, searchBuffer, 64);
        PopCompactFieldStyle();

        if (team != previousTeam) view = ViewWeapons;

        ImGui::SetCursorScreenPos(ImVec2(rowAnchor.x, rowAnchor.y + 26.0f));
        ImGui::Dummy(ImVec2(0, 8));

        float bodyHeight = ImGui::GetContentRegionAvail().y;
        if (bodyHeight < 320.0f) bodyHeight = 320.0f;

        const float gap = 8.0f;
        const float leftWidth = 156.0f;
        const float detailWidth = 240.0f;
        float middleWidth = contentWidth - leftWidth - detailWidth - gap * 2.0f;
        if (middleWidth < 200.0f) middleWidth = 200.0f;

        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f, 8.0f));

        const int knifeWeapon = SkinCatalog::FindWeapon(500);
        const int zeusWeapon = SkinCatalog::FindWeapon(31);
        const Skins::Entry knifeEntry = Skins::GetEntry(knifeWeapon, team);
        const KnifeCatalog::Model* knifeModel = KnifeCatalog::Find(knifeEntry.model);
        const int gloveIndex = Gloves::GetEntry(team).model > 0
            ? GloveCatalog::Find(Gloves::GetEntry(team).model) : -1;
        const int agentIndex = AgentCatalog::Find(Agents::GetDef(team));

        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(1.0f, 1.0f, 1.0f, 0.028f));
        ImGui::BeginChild("##skins_left", ImVec2(leftWidth, bodyHeight), false,
            ImGuiWindowFlags_NoScrollbar);
        {
            DrawPanelFrame();

            const float leftInner = ImGui::GetContentRegionAvail().x;
            const bool hasAgent = agentIndex >= 0;
            const AgentCatalog::Agent* agent = hasAgent ? &AgentCatalog::At(agentIndex) : nullptr;
            void* agentPreview = hasAgent ? SkinPreview::TextureByPath(agent->preview)
                : SkinPreview::TextureByPath(WhiteBaseTexturePath(team));

            char agentTitle[96] = "Default agent";
            if (hasAgent) {
                snprintf(agentTitle, sizeof(agentTitle), "%s", agent->name);
                char* bar = strchr(agentTitle, '|');
                if (bar) {
                    char* end = bar;
                    while (end > agentTitle && end[-1] == ' ') end--;
                    *end = '\0';
                }
            }

            const float portraitHeight = floorf(leftInner * 0.88f);
            if (InventoryCard("agent_portrait", agentTitle, "click to change agent",
                    ImGui::GetColorU32(Style::Accent), false, leftInner,
                    portraitHeight < 132.0f ? 132.0f : portraitHeight, agentPreview)) {
                view = ViewAgents;
                agentSearch[0] = '\0';
            }

            ImGui::Dummy(ImVec2(0, 8));

            const Gloves::Entry gloveEntry = Gloves::GetEntry(team);
            const GloveCatalog::Glove* glove = gloveIndex >= 0 ? &GloveCatalog::At(gloveIndex) : nullptr;
            const int gloveBaseDef = team == Gloves::kTeamCT ? 5029 : 5028;
            void* glovePreview = nullptr;
            if (glove) {
                if (gloveEntry.kit > 0) glovePreview = SkinPreview::TextureFor(glove->defIndex, gloveEntry.kit);
                if (!glovePreview && GloveCatalog::KitCount(gloveIndex) > 0) {
                    glovePreview = SkinPreview::TextureFor(glove->defIndex, GloveCatalog::KitAt(gloveIndex, 0).id);
                }
            }
            if (!glovePreview) glovePreview = SkinPreview::BaseTextureFor(gloveBaseDef);

            char gloveValue[64] = "default arms";
            if (glove) {
                char firstName[64];
                snprintf(firstName, sizeof(firstName), "%s", glove->name);
                if (gloveEntry.kit > 0) {
                    const int kitIndex = GloveCatalog::FindKit(gloveIndex, gloveEntry.kit);
                    if (kitIndex >= 0) {
                        snprintf(gloveValue, sizeof(gloveValue), "%s",
                            GloveCatalog::KitAt(gloveIndex, kitIndex).name);
                    }
                    else {
                        snprintf(gloveValue, sizeof(gloveValue), "%s", firstName);
                    }
                }
                else {
                    snprintf(gloveValue, sizeof(gloveValue), "%s", firstName);
                }
            }

            if (MiniCard("gloves_card", "GLOVES", gloveValue,
                    ImGui::GetColorU32(Style::Accent), glovePreview, leftInner, 56.0f)) {
                view = ViewGloves;
                finishSearch[0] = '\0';
            }

            ImGui::Dummy(ImVec2(0, 8));

            void* knifePreview = WeaponEntryPreview(knifeWeapon, knifeEntry);
            char knifeValue[64] = "Default knife";
            if (knifeModel) snprintf(knifeValue, sizeof(knifeValue), "%s", knifeModel->name);

            if (MiniCard("knife_card", "KNIFE", knifeValue,
                    ImGui::GetColorU32(Style::Accent), knifePreview, leftInner, 56.0f)) {
                weaponSel = knifeWeapon;
                view = ViewKnifeModels;
                finishSearch[0] = '\0';
            }

            ImGui::Dummy(ImVec2(0, 8));

            void* zeusPreview = nullptr;
            char zeusValue[64] = "default finish";
            if (zeusWeapon >= 0) {
                const Skins::Entry zeusEntry = Skins::GetEntry(zeusWeapon, team);
                zeusPreview = WeaponEntryPreview(zeusWeapon, zeusEntry);
                if (zeusEntry.kit > 0) {
                    const int kitIndex = SkinCatalog::FindKit(zeusWeapon, zeusEntry.kit);
                    if (kitIndex >= 0) {
                        snprintf(zeusValue, sizeof(zeusValue), "%s",
                            SkinCatalog::KitAt(zeusWeapon, kitIndex).name);
                    }
                }
            }

            if (zeusWeapon >= 0 && MiniCard("zeus_card", "ZEUS", zeusValue,
                    ImGui::GetColorU32(Style::Accent), zeusPreview, leftInner, 56.0f)) {
                weaponSel = zeusWeapon;
                view = ViewFinishes;
                finishSearch[0] = '\0';
            }

            ImGui::Dummy(ImVec2(0, 8));

            if (MiniCard("guns_card", "GUNS", "all weapons",
                    ImGui::GetColorU32(Style::Accent), SkinPreview::BaseTextureFor(7),
                    leftInner, 56.0f)) {
                view = ViewWeapons;
                weaponSearch[0] = '\0';
            }
        }
        ImGui::EndChild();
        ImGui::PopStyleColor();

        ImGui::SameLine(0, gap);

        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(1.0f, 1.0f, 1.0f, 0.028f));
        ImGui::BeginChild("##skins_middle", ImVec2(middleWidth, bodyHeight), false, 0);
        {
            DrawPanelFrame();

            const float gridWidth = ImGui::GetContentRegionAvail().x;
            const float gridGap = 8.0f;
            int columns = (int)floorf((gridWidth + gridGap) / 88.0f);
            if (columns < 2) columns = 2;
            if (columns > 5) columns = 5;
            const float cardWidth = floorf((gridWidth - gridGap * (columns - 1)) / (float)columns);
            const float cardHeight = GridCardHeight(cardWidth);

            if (view != ViewWeapons) {
                const char* header = "Weapons";
                if (view == ViewFinishes && weaponSel >= 0) {
                    if (weaponSel == knifeWeapon) {
                        const KnifeCatalog::Model* headerModel =
                            KnifeCatalog::Find(Skins::GetEntry(weaponSel, team).model);
                        header = headerModel ? headerModel->name : "Default knife";
                    }
                    else {
                        header = SkinCatalog::WeaponAt(weaponSel).name;
                    }
                }
                else if (view == ViewKnifeModels) header = "Knife models";
                else if (view == ViewGloves) header = "Gloves";
                else if (view == ViewGloveFinishes && gloveIndex >= 0) header = GloveCatalog::At(gloveIndex).name;
                else if (view == ViewAgents) header = "Agents";

                const ImVec2 headerAnchor = ImGui::GetCursorScreenPos();
                if (ChipButton("BACK", false, 56.0f)) {
                    if (view == ViewGloveFinishes) view = ViewGloves;
                    else if (view == ViewKnifeModels) view = ViewWeapons;
                    else if (view == ViewFinishes && weaponSel == knifeWeapon) view = ViewKnifeModels;
                    else view = ViewWeapons;
                }

                ImGui::SetCursorScreenPos(ImVec2(headerAnchor.x + 66.0f,
                    headerAnchor.y + (26.0f - ImGui::GetTextLineHeight()) * 0.5f));
                ImGui::TextColored(Style::Text, "%s", header);
                ImGui::SetCursorScreenPos(ImVec2(headerAnchor.x, headerAnchor.y + 30.0f));
            }

            if (view == ViewWeapons) {
                int shown = 0;
                const int weaponCount = SkinCatalog::WeaponCount();
                for (int i = 0; i < weaponCount; i++) {
                    const SkinCatalog::Weapon& weapon = SkinCatalog::WeaponAt(i);
                    if (weapon.defIndex == 500 || weapon.defIndex == 31) continue;
                    if (weapon.team != 0 && weapon.team != team) continue;
                    if (!ContainsNoCase(weapon.name, weaponSearch)) continue;

                    const Skins::Entry entry = Skins::GetEntry(i, team);
                    ImU32 accent = RarityColor(0);
                    char subtitle[64] = "no finish";

                    if (entry.kit > 0) {
                        const int kitIndex = SkinCatalog::FindKit(i, entry.kit);
                        if (kitIndex >= 0) {
                            const SkinCatalog::Kit& kit = SkinCatalog::KitAt(i, kitIndex);
                            accent = RarityColor(kit.rarity);
                            snprintf(subtitle, sizeof(subtitle), "%s", kit.name);
                        }
                        else {
                            accent = ImGui::GetColorU32(Style::Accent);
                            snprintf(subtitle, sizeof(subtitle), "unknown finish");
                        }
                    }

                    if (shown % columns != 0) ImGui::SameLine(0, gridGap);

                    char cardId[32];
                    snprintf(cardId, sizeof(cardId), "weapon_%d", i);
                    if (InventoryCard(cardId, weapon.name, subtitle, accent, weaponSel == i,
                            cardWidth, cardHeight, WeaponEntryPreview(i, entry))) {
                        weaponSel = i;
                        view = ViewFinishes;
                    }

                    shown++;
                }

                if (shown == 0) {
                    Widgets::TextMuted("no weapons match this loadout");
                }
            }
            else if (view == ViewFinishes) {
                if (weaponSel < 0 || weaponSel >= SkinCatalog::WeaponCount()) {
                    Widgets::TextMuted("pick a weapon first");
                }
                else {
                    const SkinCatalog::Weapon& weapon = SkinCatalog::WeaponAt(weaponSel);
                    Skins::Entry entry = Skins::GetEntry(weaponSel, team);
                    const bool isKnife = weaponSel == knifeWeapon;

                    int shown = 0;

                    if (!isKnife && !finishSearch[0]) {
                        const bool noneSelected = entry.kit <= 0;
                        if (shown % columns != 0) ImGui::SameLine(0, gridGap);
                        if (InventoryCard("finish_none", "No skin", "default finish",
                                IM_COL32(150, 150, 160, 255), noneSelected, cardWidth, cardHeight,
                                SkinPreview::BaseTextureFor(weapon.defIndex))) {
                            Skins::ResetEntry(weaponSel, team);
                            entry = Skins::GetEntry(weaponSel, team);
                        }
                        shown++;
                    }

                    if (isKnife && entry.model <= 0) {
                        Widgets::TextMuted("pick a knife model to list its finishes");
                    }
                    else {
                        static std::vector<const SkinCatalog::Kit*> sortedKits;
                        sortedKits.clear();

                        const int kitCount = isKnife ? KnifeKits::KitCount(entry.model)
                            : SkinCatalog::KitCount(weaponSel);
                        for (int k = 0; k < kitCount; k++) {
                            const int kitId = isKnife ? KnifeKits::KitIdAt(entry.model, k)
                                : SkinCatalog::KitAt(weaponSel, k).id;
                            const int kitIndex = SkinCatalog::FindKit(weaponSel, kitId);
                            if (kitIndex < 0) continue;

                            const SkinCatalog::Kit& kit = SkinCatalog::KitAt(weaponSel, kitIndex);
                            if (!ContainsNoCase(kit.name, finishSearch)) continue;
                            sortedKits.push_back(&kit);
                        }

                        std::sort(sortedKits.begin(), sortedKits.end(),
                            [](const SkinCatalog::Kit* a, const SkinCatalog::Kit* b) {
                                if (a->rarity != b->rarity) return a->rarity > b->rarity;
                                return strcmp(a->name, b->name) < 0;
                            });

                        for (std::size_t k = 0; k < sortedKits.size(); k++) {
                            const SkinCatalog::Kit& kit = *sortedKits[k];
                            if (shown % columns != 0) ImGui::SameLine(0, gridGap);

                            char cardId[32];
                            snprintf(cardId, sizeof(cardId), "kit_%d", kit.id);

                            const int previewDef = isKnife ? entry.model : weapon.defIndex;
                            void* preview = previewDef > 0
                                ? SkinPreview::TextureFor(previewDef, kit.id) : nullptr;
                            if (!preview && previewDef > 0) {
                                preview = SkinPreview::BaseTextureFor(previewDef);
                            }

                            if (InventoryCard(cardId, kit.name,
                                    kit.legacy ? "legacy model" : "new model",
                                    RarityColor(kit.rarity), entry.kit == kit.id,
                                    cardWidth, cardHeight, preview)) {
                                Skins::SetKit(weaponSel, team, kit.id);
                                entry = Skins::GetEntry(weaponSel, team);
                            }

                            shown++;
                        }

                        if (shown == 0) {
                            Widgets::TextMuted("no finishes match your search");
                        }
                    }
                }
            }
            else if (view == ViewKnifeModels) {
                Skins::Entry entry = Skins::GetEntry(knifeWeapon, team);
                int shown = 0;

                if (!finishSearch[0]) {
                    if (shown % columns != 0) ImGui::SameLine(0, gridGap);
                    if (InventoryCard("knife_default", "Default knife", "held knife",
                            IM_COL32(150, 150, 160, 255), entry.model <= 0, cardWidth, cardHeight,
                            SkinPreview::BaseTextureFor(500))) {
                        Skins::SetModel(knifeWeapon, team, 0);
                        Skins::SetKit(knifeWeapon, team, 0);
                    }
                    shown++;
                }

                for (int k = 0; k < KnifeCatalog::Count(); k++) {
                    const KnifeCatalog::Model& model = KnifeCatalog::At(k);
                    if (!ContainsNoCase(model.name, finishSearch)) continue;

                    if (shown % columns != 0) ImGui::SameLine(0, gridGap);

                    char cardId[32];
                    snprintf(cardId, sizeof(cardId), "knife_model_%d", model.defIndex);
                    if (InventoryCard(cardId, model.name, "knife model",
                            ImGui::GetColorU32(Style::Accent), entry.model == model.defIndex,
                            cardWidth, cardHeight, SkinPreview::BaseTextureFor(model.defIndex))) {
                        Skins::SetModel(knifeWeapon, team, model.defIndex);
                        Skins::SetKit(knifeWeapon, team, 0);
                        view = ViewFinishes;
                    }
                    shown++;
                }

                if (shown == 0) {
                    Widgets::TextMuted("no knife models match your search");
                }
            }
            else if (view == ViewGloves) {
                int shown = 0;
                {
                    const bool noneSelected = gloveIndex < 0;
                    const int gloveBaseDef = team == Gloves::kTeamCT ? 5029 : 5028;
                    if (shown % columns != 0) ImGui::SameLine(0, gridGap);
                    if (InventoryCard("glove_none", "Default gloves", "default arms",
                            IM_COL32(150, 150, 160, 255), noneSelected, cardWidth, cardHeight,
                            SkinPreview::BaseTextureFor(gloveBaseDef))) {
                        Gloves::ResetEntry(team);
                    }
                    shown++;
                }

                const int gloveCount = GloveCatalog::Count();
                for (int i = 0; i < gloveCount; i++) {
                    const GloveCatalog::Glove& glove = GloveCatalog::At(i);
                    if (!ContainsNoCase(glove.name, finishSearch)) continue;

                    const Gloves::Entry entry = Gloves::GetEntry(team);
                    const int kitCount = GloveCatalog::KitCount(i);
                    const bool selected = entry.model == glove.defIndex;

                    void* preview = nullptr;
                    if (selected && entry.kit > 0) {
                        preview = SkinPreview::TextureFor(glove.defIndex, entry.kit);
                    }
                    if (!preview && kitCount > 0) {
                        preview = SkinPreview::TextureFor(glove.defIndex, GloveCatalog::KitAt(i, 0).id);
                    }
                    if (!preview) {
                        preview = SkinPreview::BaseTextureFor(team == Gloves::kTeamCT ? 5029 : 5028);
                    }

                    uint8_t rarity = 5;
                    char subtitle[64];
                    if (selected && entry.kit > 0) {
                        const int kitIndex = GloveCatalog::FindKit(i, entry.kit);
                        if (kitIndex >= 0) {
                            const GloveCatalog::Kit& kit = GloveCatalog::KitAt(i, kitIndex);
                            rarity = kit.rarity;
                            snprintf(subtitle, sizeof(subtitle), "%s", kit.name);
                        }
                        else {
                            snprintf(subtitle, sizeof(subtitle), "%d finishes", kitCount);
                        }
                    }
                    else {
                        snprintf(subtitle, sizeof(subtitle), "%d finishes", kitCount);
                    }

                    if (shown % columns != 0) ImGui::SameLine(0, gridGap);

                    char cardId[32];
                    snprintf(cardId, sizeof(cardId), "glove_%d", i);
                    if (InventoryCard(cardId, glove.name, subtitle, RarityColor(rarity), selected,
                            cardWidth, cardHeight, preview)) {
                        Gloves::SetModel(team, glove.defIndex);
                        view = ViewGloveFinishes;
                    }
                    shown++;
                }
            }
            else if (view == ViewGloveFinishes) {
                if (gloveIndex < 0) {
                    Widgets::TextMuted("pick a glove model first");
                }
                else {
                    const GloveCatalog::Glove& glove = GloveCatalog::At(gloveIndex);
                    Gloves::Entry entry = Gloves::GetEntry(team);
                    const int gloveBaseDef = team == Gloves::kTeamCT ? 5029 : 5028;
                    int shown = 0;

                    if (!finishSearch[0]) {
                        const bool noneSelected = entry.kit <= 0;
                        void* nonePreview = nullptr;
                        if (GloveCatalog::KitCount(gloveIndex) > 0) {
                            nonePreview = SkinPreview::TextureFor(glove.defIndex,
                                GloveCatalog::KitAt(gloveIndex, 0).id);
                        }
                        if (!nonePreview) nonePreview = SkinPreview::BaseTextureFor(gloveBaseDef);
                        if (shown % columns != 0) ImGui::SameLine(0, gridGap);
                        if (InventoryCard("glove_finish_none", "No finish", "default finish",
                                IM_COL32(150, 150, 160, 255), noneSelected, cardWidth, cardHeight,
                                nonePreview)) {
                            Gloves::SetKit(team, 0);
                            entry = Gloves::GetEntry(team);
                        }
                        shown++;
                    }

                    const int kitCount = GloveCatalog::KitCount(gloveIndex);
                    static std::vector<const GloveCatalog::Kit*> sortedGloveKits;
                    sortedGloveKits.clear();
                    for (int k = 0; k < kitCount; k++) {
                        const GloveCatalog::Kit& kit = GloveCatalog::KitAt(gloveIndex, k);
                        if (!ContainsNoCase(kit.name, finishSearch)) continue;
                        sortedGloveKits.push_back(&kit);
                    }

                    std::sort(sortedGloveKits.begin(), sortedGloveKits.end(),
                        [](const GloveCatalog::Kit* a, const GloveCatalog::Kit* b) {
                            if (a->rarity != b->rarity) return a->rarity > b->rarity;
                            return strcmp(a->name, b->name) < 0;
                        });

                    for (std::size_t k = 0; k < sortedGloveKits.size(); k++) {
                        const GloveCatalog::Kit& kit = *sortedGloveKits[k];

                        if (shown % columns != 0) ImGui::SameLine(0, gridGap);

                        char cardId[32];
                        snprintf(cardId, sizeof(cardId), "glove_kit_%d", kit.id);

                        void* preview = SkinPreview::TextureFor(glove.defIndex, kit.id);
                        if (!preview) preview = SkinPreview::BaseTextureFor(gloveBaseDef);

                        if (InventoryCard(cardId, kit.name, "glove finish", RarityColor(kit.rarity),
                                entry.kit == kit.id, cardWidth, cardHeight, preview)) {
                            Gloves::SetKit(team, kit.id);
                            entry = Gloves::GetEntry(team);
                        }
                        shown++;
                    }

                    if (shown == 0) {
                        Widgets::TextMuted("no finishes match your search");
                    }
                }
            }
            else if (view == ViewAgents) {
                int shown = 0;
                {
                    const bool noneSelected = Agents::GetDef(team) <= 0;
                    if (shown % columns != 0) ImGui::SameLine(0, gridGap);
                    if (InventoryCard("agent_none", "No agent", "default model",
                            IM_COL32(150, 150, 160, 255), noneSelected, cardWidth, cardHeight,
                            SkinPreview::TextureByPath(WhiteBaseTexturePath(team)))) {
                        Agents::SetDef(team, 0);
                    }
                    shown++;
                }

                const int agentCount = AgentCatalog::Count();
                for (int i = 0; i < agentCount; i++) {
                    const AgentCatalog::Agent& agent = AgentCatalog::At(i);
                    if (agent.team != team) continue;
                    if (!ContainsNoCase(agent.name, agentSearch)) continue;

                    const bool selected = Agents::GetDef(team) == agent.defIndex;
                    void* preview = SkinPreview::TextureByPath(agent.preview);

                    char title[96];
                    char subtitle[64];
                    const char* bar = strchr(agent.name, '|');
                    if (bar) {
                        size_t titleLen = (size_t)(bar - agent.name);
                        while (titleLen > 0 && agent.name[titleLen - 1] == ' ') titleLen--;
                        if (titleLen >= sizeof(title)) titleLen = sizeof(title) - 1;
                        memcpy(title, agent.name, titleLen);
                        title[titleLen] = '\0';

                        const char* sub = bar + 1;
                        while (*sub == ' ') sub++;
                        snprintf(subtitle, sizeof(subtitle), "%s", sub);
                    }
                    else {
                        snprintf(title, sizeof(title), "%s", agent.name);
                        snprintf(subtitle, sizeof(subtitle), "agent");
                    }

                    if (shown % columns != 0) ImGui::SameLine(0, gridGap);

                    char cardId[32];
                    snprintf(cardId, sizeof(cardId), "agent_%d", agent.defIndex);
                    if (InventoryCard(cardId, title, subtitle, RarityColor(agent.rarity), selected,
                            cardWidth, cardHeight, preview)) {
                        Agents::SetDef(team, agent.defIndex);
                    }
                    shown++;
                }

                if (shown <= 1) {
                    Widgets::TextMuted("no agents match your search");
                }
            }
        }
        ImGui::EndChild();
        ImGui::PopStyleColor();

        ImGui::SameLine(0, gap);

        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(1.0f, 1.0f, 1.0f, 0.028f));
        ImGui::BeginChild("##skins_detail", ImVec2(detailWidth, bodyHeight), false, 0);
        {
            DrawPanelFrame();
            const float detailInner = ImGui::GetContentRegionAvail().x;

            if (view == ViewAgents) {
                DrawAgentDetail(team, detailInner);
            }
            else if (view == ViewGloves || view == ViewGloveFinishes) {
                DrawGloveDetail(gloveIndex, team, detailInner);
            }
            else {
                DrawWeaponDetail(weaponSel, team, detailInner);
            }
        }
        ImGui::EndChild();
        ImGui::PopStyleColor();
        ImGui::PopStyleVar();
    }

    static void PushCompactFieldStyle() {
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(8.0f, 4.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 4.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f);
        ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.11f, 0.11f, 0.13f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, ImVec4(0.14f, 0.14f, 0.16f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_FrameBgActive, ImVec4(0.16f, 0.16f, 0.19f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.20f, 0.20f, 0.24f, 1.0f));
    }

    static void PopCompactFieldStyle() {
        ImGui::PopStyleVar(3);
        ImGui::PopStyleColor(4);
    }

    static void DrawMenuCard() {
        int menuKey = GetMenuKey();
        int unloadKey = GetUnloadKey();

        Widgets::BeginCard("MENU", 2);
        if (Widgets::Keybind("Menu key", &menuKey)) {
            SetMenuKey(menuKey);
        }
        if (Widgets::Keybind("Unload key", &unloadKey)) {
            SetUnloadKey(unloadKey);
        }
        Widgets::EndCard();
    }

    static void DrawThemeCard() {
        float accent[4] = { Style::Accent.x, Style::Accent.y, Style::Accent.z, 1.0f };

        Widgets::BeginCard("APPEARANCE", 1);
        if (Widgets::ColorPicker("Accent color", accent)) {
            Style::SetAccent(accent[0], accent[1], accent[2]);
            Style::Apply();
        }
        Widgets::EndCard();
    }

    static bool g_deleteRequested = false;

    static void DrawConfigCard() {
        Widgets::BeginCard("CONFIG", 2);

        ImGui::PushID("cfg_name");
        ImVec2 namePos = ImGui::GetCursorScreenPos();
        const float nameAvail = ImGui::GetContentRegionAvail().x;
        const float rowH = Style::RowHeight;
        const float inputW = 190.0f;
        const float inputH = 22.0f;

        ImGui::Dummy(ImVec2(nameAvail, rowH));

        const ImVec2 nameLabelSize = ImGui::CalcTextSize("Name");
        ImGui::GetWindowDrawList()->AddText(
            ImVec2(namePos.x + Style::RowInnerPad, namePos.y + rowH * 0.5f - nameLabelSize.y * 0.5f),
            ImGui::GetColorU32(Style::Text), "Name");

        ImGui::SetCursorScreenPos(ImVec2(
            namePos.x + nameAvail - Style::RowInnerPad - inputW,
            namePos.y + rowH * 0.5f - inputH * 0.5f));
        ImGui::SetNextItemWidth(inputW);
        PushCompactFieldStyle();
        ImGui::InputTextWithHint("##name", "config name", g_configNameBuf, sizeof(g_configNameBuf));
        PopCompactFieldStyle();

        ImGui::SetCursorScreenPos(ImVec2(namePos.x, namePos.y + rowH));
        ImGui::PopID();

        ImVec2 actionPos = ImGui::GetCursorScreenPos();
        const float actionAvail = ImGui::GetContentRegionAvail().x;

        char currentLabel[96];
        snprintf(currentLabel, sizeof(currentLabel), "current: %s",
            ConfigManager::GetCurrentName().c_str());
        const ImVec2 currentSize = ImGui::CalcTextSize(currentLabel);
        ImGui::GetWindowDrawList()->AddText(
            ImVec2(actionPos.x + Style::RowInnerPad,
                actionPos.y + rowH * 0.5f - currentSize.y * 0.5f),
            ImGui::GetColorU32(Style::TextMuted), currentLabel);

        const float btnH = 22.0f;
        const float saveW = 78.0f;
        const float deleteW = 66.0f;
        const float btnY = actionPos.y + (rowH - btnH) * 0.5f;
        const ImVec4 accent = Style::Accent;

        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0, 3));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 4.0f);

        ImGui::SetCursorScreenPos(ImVec2(
            actionPos.x + actionAvail - Style::RowInnerPad - saveW - 6.0f - deleteW,
            btnY));

        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.13f, 0.13f, 0.15f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.21f, 0.11f, 0.11f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.31f, 0.13f, 0.14f, 1.0f));
        if (ImGui::Button("Delete", ImVec2(deleteW, btnH))) {
            if (g_configNameBuf[0] && ConfigManager::Exists(g_configNameBuf)) {
                g_pendingDelete = g_configNameBuf;
                g_deleteRequested = true;
            }
        }
        ImGui::PopStyleColor(3);

        ImGui::SameLine(0, 6.0f);

        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(accent.x, accent.y, accent.z, 0.72f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(accent.x, accent.y, accent.z, 0.92f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive,
            ImVec4(accent.x * 0.85f, accent.y * 0.85f, accent.z * 0.85f, 1.0f));
        if (ImGui::Button("Save", ImVec2(saveW, btnH))) {
            if (g_configNameBuf[0]) ConfigManager::Save(g_configNameBuf);
        }
        ImGui::PopStyleColor(3);

        ImGui::PopStyleVar(2);

        ImGui::SetCursorScreenPos(ImVec2(actionPos.x, actionPos.y + rowH));
        Widgets::EndCard();
    }

    static void DrawPanicCard() {
        Widgets::BeginCard("EMERGENCY", 1);

        ImVec2 pos = ImGui::GetCursorScreenPos();
        const float avail = ImGui::GetContentRegionAvail().x;
        const float rowH = Style::RowHeight;

        const ImVec2 labelSize = ImGui::CalcTextSize("Disable all features");
        ImGui::GetWindowDrawList()->AddText(
            ImVec2(pos.x + Style::RowInnerPad, pos.y + rowH * 0.5f - labelSize.y * 0.5f),
            ImGui::GetColorU32(Style::Text), "Disable all features");

        const float btnW = 66.0f;
        const float btnH = 22.0f;
        ImGui::SetCursorScreenPos(ImVec2(
            pos.x + avail - Style::RowInnerPad - btnW,
            pos.y + (rowH - btnH) * 0.5f));

        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0, 3));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 4.0f);
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.26f, 0.09f, 0.10f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.38f, 0.11f, 0.12f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.46f, 0.13f, 0.14f, 1.0f));
        if (ImGui::Button("Panic", ImVec2(btnW, btnH))) {
            ConfigManager::DisableAll();
        }
        ImGui::PopStyleColor(3);
        ImGui::PopStyleVar(2);

        ImGui::SetCursorScreenPos(ImVec2(pos.x, pos.y + rowH));
        Widgets::EndCard();
    }

    static void DrawSavedConfigsCard() {
        const auto configs = ConfigManager::List();
        const std::string current = ConfigManager::GetCurrentName();
        const int rows = configs.empty() ? 1 : (int)configs.size();
        const ImVec4 accent = Style::Accent;

        Widgets::BeginCard("SAVED CONFIGS", rows);

        if (configs.empty()) {
            ImVec2 pos = ImGui::GetCursorScreenPos();
            ImGui::Dummy(ImVec2(0, Style::RowHeight));
            const ImVec2 textSize = ImGui::CalcTextSize("no configs saved yet");
            ImGui::GetWindowDrawList()->AddText(
                ImVec2(pos.x + Style::RowInnerPad,
                    pos.y + Style::RowHeight * 0.5f - textSize.y * 0.5f),
                ImGui::GetColorU32(Style::TextDim), "no configs saved yet");
        }
        else {
            for (const auto& name : configs) {
                ImGui::PushID(name.c_str());

                ImVec2 pos = ImGui::GetCursorScreenPos();
                const float avail = ImGui::GetContentRegionAvail().x;
                const float rowH = Style::RowHeight;

                ImGui::InvisibleButton("##row", ImVec2(avail, rowH));
                const bool clicked = ImGui::IsItemClicked();
                const bool hovered = ImGui::IsItemHovered();
                const bool isCurrent = (name == current);

                ImDrawList* d = ImGui::GetWindowDrawList();
                if (isCurrent) {
                    d->AddRectFilled(pos, ImVec2(pos.x + avail, pos.y + rowH),
                        ImGui::GetColorU32(ImVec4(accent.x, accent.y, accent.z, 0.10f)), 4.0f);
                    d->AddRectFilled(
                        ImVec2(pos.x, pos.y + 8.0f),
                        ImVec2(pos.x + 2.0f, pos.y + rowH - 8.0f),
                        ImGui::GetColorU32(accent), 1.0f);
                }
                else if (hovered) {
                    d->AddRectFilled(pos, ImVec2(pos.x + avail, pos.y + rowH),
                        ImGui::GetColorU32(Style::ControlHover), Style::RoundingControl);
                }

                const ImVec2 textSize = ImGui::CalcTextSize(name.c_str());
                d->AddText(
                    ImVec2(pos.x + 14.0f, pos.y + rowH * 0.5f - textSize.y * 0.5f),
                    ImGui::GetColorU32(isCurrent ? Style::Text : Style::TextMuted),
                    name.c_str());

                if (clicked) {
                    ConfigManager::Load(name);
                    strncpy_s(g_configNameBuf, name.c_str(), sizeof(g_configNameBuf) - 1);
                }

                ImGui::PopID();
            }
        }

        Widgets::EndCard();
    }

    static void DrawSystemMenuPage() {
        const float totalW = ImGui::GetContentRegionAvail().x;
        const float gap = 10.0f;
        const float colW = (totalW - gap) * 0.5f;

        ImGui::BeginChild("##sys_left", ImVec2(colW, 0), false,
            ImGuiWindowFlags_NoScrollWithMouse);
        Widgets::SmoothScroll();
        DrawMenuCard();
        ImGui::EndChild();

        ImGui::SameLine(0, gap);

        ImGui::BeginChild("##sys_right", ImVec2(colW, 0), false,
            ImGuiWindowFlags_NoScrollWithMouse);
        Widgets::SmoothScroll();
        DrawThemeCard();
        ImGui::EndChild();
    }

    static void DrawConfigTab() {
        const float totalW = ImGui::GetContentRegionAvail().x;
        const float gap = 10.0f;
        const float colW = (totalW - gap) * 0.5f;

        ImGui::BeginChild("##config_col_left", ImVec2(colW, 0), false,
            ImGuiWindowFlags_NoScrollWithMouse);
        Widgets::SmoothScroll();

        DrawMenuCard();
        DrawConfigCard();
        DrawPanicCard();

        ImGui::EndChild();

        ImGui::SameLine(0, gap);

        ImGui::BeginChild("##config_col_right", ImVec2(colW, 0), false,
            ImGuiWindowFlags_NoScrollWithMouse);
        Widgets::SmoothScroll();

        DrawSavedConfigsCard();

        ImGui::EndChild();

        if (g_deleteRequested) {
            g_deleteRequested = false;
            ImGui::OpenPopup("Delete Config");
        }

        if (ImGui::BeginPopupModal("Delete Config", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
            ImGui::Text("Delete \"%s\"?", g_pendingDelete.c_str());
            ImGui::Dummy(ImVec2(0, 8));

            if (ImGui::Button("Yes", ImVec2(80, 0))) {
                ConfigManager::Delete(g_pendingDelete);
                g_pendingDelete.clear();
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
            if (ImGui::Button("No", ImVec2(80, 0))) {
                g_pendingDelete.clear();
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }
    }

    static ImGuiWindow* g_rootWindow = nullptr;

    static void DrawWindowShadow(ImVec2 pos, ImVec2 size) {
        ImDrawList* d = ImGui::GetBackgroundDrawList();
        for (int i = 18; i >= 1; i--) {
            const float pad = (float)i;
            const float t = 1.0f - (float)i / 19.0f;
            const float alpha = 0.02f * t;
            d->AddRectFilled(
                ImVec2(pos.x - pad, pos.y - pad + 4.0f),
                ImVec2(pos.x + size.x + pad, pos.y + size.y + pad + 4.0f),
                ImGui::GetColorU32(ImVec4(0.0f, 0.0f, 0.0f, alpha)),
                Style::Rounding + pad);
        }
    }

    static void DrawContentHeader(const char* title, const char* subtitle) {
        ImGui::PushID("##content_header");

        const ImVec2 pos = ImGui::GetCursorScreenPos();
        const float avail = ImGui::GetContentRegionAvail().x;
        const float headerH = 36.0f;

        ImGui::InvisibleButton("##drag", ImVec2(avail, headerH));
        if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left) && g_rootWindow) {
            const ImVec2 delta = ImGui::GetIO().MouseDelta;
            ImGui::SetWindowPos(g_rootWindow,
                ImVec2(g_rootWindow->Pos.x + delta.x, g_rootWindow->Pos.y + delta.y));
        }

        ImDrawList* d = ImGui::GetWindowDrawList();

        ImGui::PushFont(Style::Title());
        const ImVec2 titleSize = ImGui::CalcTextSize(title);
        d->AddText(ImVec2(pos.x + 2.0f, pos.y + headerH * 0.5f - titleSize.y * 0.5f),
            ImGui::GetColorU32(Style::Text), title);
        ImGui::PopFont();

        if (Style::Regular()) {
            const ImVec2 subSize = ImGui::CalcTextSize(subtitle);
            d->AddText(Style::Regular(), 12.0f,
                ImVec2(pos.x + titleSize.x + 14.0f,
                    pos.y + headerH * 0.5f - subSize.y * 0.5f + 1.0f),
                ImGui::GetColorU32(Style::TextDim), subtitle);
        }

        d->AddLine(ImVec2(pos.x, pos.y + headerH),
            ImVec2(pos.x + avail, pos.y + headerH),
            ImGui::GetColorU32(Style::Separator), 1.0f);

        ImGui::SetCursorScreenPos(ImVec2(pos.x, pos.y + headerH + 6.0f));
        ImGui::PopID();
    }

    static void DrawPageContent(int page) {
        switch (page) {
        case PAGE_AIM:       DrawCombatHeader(); DrawAimSubTab();      break;
        case PAGE_TRIGGER:   DrawCombatHeader(); DrawTriggerSubTab();  break;
        case PAGE_CHAMS:     DrawChamsCard();                          break;
        case PAGE_GLOW:      DrawGlowCard();                           break;
        case PAGE_ESP:       DrawEspSubTab();                          break;
        case PAGE_INFO:      DrawInfoSubTab();                         break;
        case PAGE_BACKTRACK: DrawBacktrackSubTab();                    break;
        case PAGE_ITEMS:     DrawItemsTab();                           break;
        case PAGE_MISC:      DrawMiscContent();                        break;
        case PAGE_WORLD:     DrawWorldEffectsTab();                    break;
        case PAGE_GRENADES:  GrenadeHelper::DrawMenu();                break;
        case PAGE_MOVEMENT:  DrawMovementTab();                        break;
        case PAGE_SKINS:     DrawSkinsTab();                           break;
        case PAGE_MENU:      DrawSystemMenuPage();                     break;
        case PAGE_CONFIG:    DrawConfigTab();                          break;
        }
    }

    void Draw(float alpha) {
        ImGui::PushStyleVar(ImGuiStyleVar_Alpha, alpha);

        SteamUser::Update();

        ImGuiIO& io = ImGui::GetIO();
        ImGui::SetNextWindowPos(
            ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f),
            ImGuiCond_FirstUseEver, ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowSize(
            ImVec2(Style::WindowWidth, Style::WindowHeight),
            ImGuiCond_FirstUseEver);

        ImGuiWindowFlags flags =
            ImGuiWindowFlags_NoTitleBar |
            ImGuiWindowFlags_NoResize |
            ImGuiWindowFlags_NoCollapse |
            ImGuiWindowFlags_NoScrollbar |
            ImGuiWindowFlags_NoScrollWithMouse |
            ImGuiWindowFlags_NoBringToFrontOnFocus |
            ImGuiWindowFlags_NoSavedSettings;

        ImGui::Begin("##lavender_root", nullptr, flags);
        g_rootWindow = ImGui::GetCurrentWindow();

        const ImVec2 winPos = ImGui::GetWindowPos();
        const ImVec2 winSize = ImGui::GetWindowSize();
        DrawWindowShadow(winPos, winSize);

        ImDrawList* rootDraw = ImGui::GetWindowDrawList();
        const ImVec2 winEnd(winPos.x + winSize.x, winPos.y + winSize.y);

        ID3D11ShaderResourceView* blurSrv = Blur::SRV();
        if (Blur::Ready() && blurSrv &&
            io.DisplaySize.x > 1.0f && io.DisplaySize.y > 1.0f) {
            const ImVec2 uv0(winPos.x / io.DisplaySize.x, winPos.y / io.DisplaySize.y);
            const ImVec2 uv1(winEnd.x / io.DisplaySize.x, winEnd.y / io.DisplaySize.y);
            rootDraw->AddImageRounded((ImTextureID)(intptr_t)blurSrv, winPos, winEnd,
                uv0, uv1, IM_COL32(255, 255, 255, 255), Style::Rounding);
        }

        rootDraw->AddRectFilled(winPos, winEnd,
            ImGui::GetColorU32(Style::WindowTint), Style::Rounding);
        rootDraw->AddRectFilled(winPos,
            ImVec2(winPos.x + Style::SidebarWidth, winEnd.y),
            ImGui::GetColorU32(Style::SidebarTint),
            Style::Rounding, ImDrawFlags_RoundCornersLeft);
        rootDraw->AddRectFilled(
            ImVec2(winPos.x + Style::SidebarWidth, winPos.y), winEnd,
            ImGui::GetColorU32(Style::Panel),
            Style::Rounding, ImDrawFlags_RoundCornersRight);

        rootDraw->AddRect(
            ImVec2(winPos.x + 0.5f, winPos.y + 0.5f),
            ImVec2(winEnd.x - 0.5f, winEnd.y - 0.5f),
            ImGui::GetColorU32(Style::Border),
            Style::Rounding, 0, 1.0f);
        rootDraw->AddLine(
            ImVec2(winPos.x + Style::Rounding, winPos.y + 0.5f),
            ImVec2(winEnd.x - Style::Rounding, winPos.y + 0.5f),
            ImGui::GetColorU32(ImVec4(1.0f, 1.0f, 1.0f, 0.22f)), 1.0f);

        ImGui::BeginChild("##sidebar", ImVec2(Style::SidebarWidth - Style::Padding * 2.0f, 0), false);
        {
            const float sidePad = 16.0f;
            ImDrawList* sd = ImGui::GetWindowDrawList();
            const float sideW = ImGui::GetContentRegionAvail().x;
            const ImVec4 accent = Style::Accent;

            ImGui::Dummy(ImVec2(0, 14));

            const ImVec2 logoStart = ImGui::GetCursorScreenPos();
            ImGui::Dummy(ImVec2(0, 30));

            const float logoX = logoStart.x + sidePad + 6.0f;
            const float logoY = logoStart.y + 16.0f;

            sd->AddQuadFilled(
                ImVec2(logoX, logoY - 6.0f),
                ImVec2(logoX + 6.0f, logoY),
                ImVec2(logoX, logoY + 6.0f),
                ImVec2(logoX - 6.0f, logoY),
                ImGui::GetColorU32(accent));

            sd->AddText(Style::Title(), 19.0f,
                ImVec2(logoX + 15.0f, logoY - 9.5f),
                ImGui::GetColorU32(Style::Text), "LAVENDER");

            if (Style::Regular()) {
                sd->AddText(Style::Regular(), 11.0f,
                    ImVec2(logoX + 15.0f, logoY + 6.0f),
                    ImGui::GetColorU32(Style::TextDim), "legit cheat");
            }

            if (!g_navInit) {
                g_openSection = SectionOfPage(g_page);
                g_navInit = true;
            }

            const float kNavDur = 0.13f;
            const float navDt = ImGui::GetIO().DeltaTime;

            for (int s = 0; s < IM_ARRAYSIZE(kSections); ++s) {
                const NavSection& section = kSections[s];
                const int childCount = section.last - section.first + 1;
                const bool single = (childCount == 1);
                const bool open = (g_openSection == s);
                const bool activeSection = (g_page >= section.first && g_page <= section.last);

                const float target = (single || open) ? 1.0f : 0.0f;
                float& anim = g_sectionAnim[s];
                const float step = navDt / kNavDur;
                if (target > anim)      anim = ImMin(target, anim + step);
                else if (target < anim) anim = ImMax(target, anim - step);

                const float ease = anim;

                ImGui::Dummy(ImVec2(0, 8));

                if (Widgets::SidebarMain(section.name, activeSection, !single, ease)) {
                    if (single) {
                        g_page = section.first;
                        g_openSection = -1;
                    }
                    else if (open) {
                        g_openSection = -1;
                    }
                    else {
                        g_openSection = s;
                        if (!activeSection) g_page = section.first;
                    }
                }

                if (!single) {
                    for (int p = section.first; p <= section.last; ++p) {
                        Widgets::SidebarItem(kPageTitles[p], "", &g_page, p, ease);
                    }
                }
            }

            const float footerH = 70.0f;
            const float footerY = ImGui::GetWindowHeight() - footerH;
            const float footerGap = footerY - ImGui::GetCursorPosY();
            if (footerGap > 0.0f) {
                ImGui::Dummy(ImVec2(0, footerGap));
            }

            const ImVec2 footerPos = ImGui::GetCursorScreenPos();
            sd->AddLine(
                ImVec2(footerPos.x + sidePad, footerPos.y),
                ImVec2(footerPos.x + sideW - sidePad, footerPos.y),
                ImGui::GetColorU32(Style::Separator), 1.0f);

            if (Style::Regular()) {
                const float avatarSize = 40.0f;
                const float avatarX = footerPos.x + sidePad + 2.0f;
                const float avatarY = footerPos.y + (footerH - avatarSize) * 0.5f - 2.0f;
                const ImVec2 avatarCenter(avatarX + avatarSize * 0.5f, avatarY + avatarSize * 0.5f);

                const ImVec2 avatarMin(avatarX, avatarY);
                const ImVec2 avatarMax(avatarX + avatarSize, avatarY + avatarSize);
                const float avatarRound = 9.0f;

                void* avatar = SteamUser::AvatarTexture();
                if (avatar) {
                    sd->AddImageRounded((ImTextureID)(intptr_t)avatar, avatarMin, avatarMax,
                        ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f),
                        IM_COL32_WHITE, avatarRound);
                }
                else {
                    sd->AddRectFilled(avatarMin, avatarMax,
                        ImGui::GetColorU32(Style::ControlHover), avatarRound);

                    const char* persona = SteamUser::PersonaName();
                    char letter[2] = { (persona && persona[0]) ? persona[0] : '?', 0 };
                    if (letter[0] >= 'a' && letter[0] <= 'z') {
                        letter[0] = (char)(letter[0] - ('a' - 'A'));
                    }
                    const ImVec2 letterSize = ImGui::CalcTextSize(letter);
                    sd->AddText(ImVec2(avatarCenter.x - letterSize.x * 0.5f,
                        avatarCenter.y - letterSize.y * 0.5f),
                        ImGui::GetColorU32(Style::Text), letter);
                }

                sd->AddRect(avatarMin, avatarMax,
                    ImGui::GetColorU32(ImVec4(1.0f, 1.0f, 1.0f, 0.14f)), avatarRound, 0, 1.2f);

                const float textX = avatarX + avatarSize + 12.0f;
                const float textWidth = (footerPos.x + sideW - sidePad) - textX;

                sd->AddText(Style::Regular(), 11.0f,
                    ImVec2(textX, footerPos.y + 18.0f),
                    ImGui::GetColorU32(Style::TextDim), "Welcome Back");

                const char* name = SteamUser::PersonaName();
                if (!name || name[0] == '\0') name = "player";
                ClippedText(sd, ImVec2(textX, footerPos.y + 36.0f), textWidth,
                    ImGui::GetColorU32(Style::Text), name);
            }

            ImGui::Dummy(ImVec2(0, footerH - 6.0f));
        }
        ImGui::EndChild();

        ImGui::SameLine(Style::SidebarWidth + Style::Padding);

        ImGui::BeginChild("##content", ImVec2(0, 0), false,
            ImGuiWindowFlags_NoScrollWithMouse);
        {
            Widgets::SmoothScroll();
            ImGui::Dummy(ImVec2(0, 4));
            DrawContentHeader(kPageTitles[g_page], kPageSubtitles[g_page]);
            DrawPageContent(g_page);
        }
        ImGui::EndChild();

        ImGui::End();
        ImGui::PopStyleVar();
    }

}
