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
#include "../core/features/combat/legit/triggerbot/Triggerbot.h"
#include "../core/features/combat/legit/aim/Aim.h"
#include "../core/features/combat/legit/rcs/Rcs.h"
#include "../core/features/visuals/grenade/Grenade.h"
#include "../core/features/visuals/grenade/GrenadeHelper.h"
#include "../core/features/movement/Movement.h"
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
#include "../core/features/fun/Minigames.h"
#include "../core/config/ConfigManager.h"

namespace Menu {

    static int g_activeTab = 0;
    static int g_legitSubTab = 0;
    static int g_visualsSubTab = 0;
    static int g_worldSubTab = 0;
    static int g_menuKey = VK_INSERT;
    static int g_unloadKey = VK_END;
    static char g_configNameBuf[64] = "default";
    static std::string g_pendingDelete;

    static const char* kLegitSubTabs[] = { "Aim", "Trigger" };
    static const char* kVisualsSubTabs[] = { "Chams", "Glow", "ESP", "Info", "Backtrack", "Items" };
    static const char* kWorldSubTabs[] = { "Effects", "Grenades" };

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

    static void DrawHitboxDropdown(const char* id, uint32_t* hitboxes, const std::function<void(uint32_t)>& setter) {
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
                ImGui::GetColorU32(ImVec4(1, 1, 1, 0.030f)), 4.0f);
        }

        ImVec2 labelSize = ImGui::CalcTextSize("Hitboxes");
        d->AddText(ImVec2(pos.x + Style::RowInnerPad, pos.y + rowH * 0.5f - labelSize.y * 0.5f),
            ImGui::GetColorU32(Style::Text), "Hitboxes");

        char preview[128] = "";
        for (int i = 0; i < 7; i++) {
            if (*hitboxes & (1u << i)) {
                if (preview[0]) strcat_s(preview, ", ");
                strcat_s(preview, kHitboxNames[i]);
            }
        }
        if (!preview[0]) strcpy_s(preview, "None");

        ImVec2 ts = ImGui::CalcTextSize(preview);
        d->AddText(ImVec2(pos.x + avail - ts.x - Style::RowInnerPad, pos.y + rowH * 0.5f - ts.y * 0.5f),
            ImGui::GetColorU32(Style::TextMuted), preview);

        if (clicked) ImGui::OpenPopup("##hb_popup");

        if (ImGui::BeginPopup("##hb_popup")) {
            for (int i = 0; i < 7; i++) {
                bool on = (*hitboxes & (1u << i)) != 0;
                if (ImGui::Checkbox(kHitboxNames[i], &on)) {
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
            ImGui::GetColorU32(Style::Border), 1.0f);

        ImGui::Dummy(ImVec2(0, 8));
        ImGui::PopID();
    }

    static void DrawAimCard() {
        bool enabled = Aim::IsEnabled();
        int key = Aim::GetKey();
        bool teamCheck = Aim::IsTeamCheck();
        float fov = Aim::GetFov();
        int smooth = Aim::GetSmooth();
        bool humanize = Aim::IsHumanize();
        float humanizeAmount = Aim::GetHumanizeAmount();

        int rows = 6;
        if (humanize) rows += 1;

        Widgets::BeginCard("AIMBOT", rows);

        if (Widgets::Toggle("Enabled", &enabled)) {
            Aim::SetEnabled(enabled);
        }
        if (Widgets::Keybind("Aim key", &key)) {
            Aim::SetKey(key);
        }
        if (Widgets::Toggle("Team check", &teamCheck)) {
            Aim::SetTeamCheck(teamCheck);
        }
        if (Widgets::SliderFloat("FOV", &fov, 0.5f, 180.0f, "%.1f")) {
            Aim::SetFov(fov);
        }
        if (Widgets::SliderInt("Smooth", &smooth, 1, 30)) {
            Aim::SetSmooth(smooth);
        }
        if (Widgets::Toggle("Humanize", &humanize)) {
            Aim::SetHumanize(humanize);
        }
        if (humanize) {
            if (Widgets::SliderFloat("Humanize amount", &humanizeAmount, 0.0f, 1.0f, "%.2f")) {
                Aim::SetHumanizeAmount(humanizeAmount);
            }
        }

        Widgets::EndCard();
    }

    static void DrawRcsCard() {
        bool enabled = Rcs::IsEnabled();
        float pitch = Rcs::GetPitch();
        float yaw = Rcs::GetYaw();
        int startBullet = Rcs::GetStartBullet();
        float dampening = Rcs::GetDampening();

        Widgets::BeginCard("RECOIL CONTROL", 5);

        if (Widgets::Toggle("Enabled", &enabled)) {
            Rcs::SetEnabled(enabled);
        }
        if (Widgets::SliderFloat("Pitch", &pitch, 0.0f, 100.0f, "%.0f%%")) {
            Rcs::SetPitch(pitch);
        }
        if (Widgets::SliderFloat("Yaw", &yaw, 0.0f, 100.0f, "%.0f%%")) {
            Rcs::SetYaw(yaw);
        }
        if (Widgets::SliderInt("Start bullet", &startBullet, 1, 10)) {
            Rcs::SetStartBullet(startBullet);
        }
        if (Widgets::SliderFloat("Dampening", &dampening, 0.0f, 100.0f, "%.0f%%")) {
            Rcs::SetDampening(dampening);
        }

        Widgets::EndCard();
    }

    static void DrawAimTargetingCard() {
        int priority = Aim::GetPriority();

        Widgets::BeginCard("TARGETING", 1);
        if (Widgets::Combo("Priority", &priority, kAimPriorityNames, IM_ARRAYSIZE(kAimPriorityNames))) {
            Aim::SetPriority(priority);
        }
        Widgets::EndCard();
    }

    static void DrawAimHitboxCard() {
        uint32_t hitboxes = Aim::GetHitboxes();
        bool multiPoint = Aim::IsMultiPoint();
        float multiPointScale = Aim::GetMultiPointScale();

        int rows = 2;
        if (multiPoint) rows += 1;

        Widgets::BeginCard("HITBOXES", rows);
        DrawHitboxDropdown("##aim_hb", &hitboxes, [](uint32_t mask) { Aim::SetHitboxes(mask); });
        if (Widgets::Toggle("Multipoint", &multiPoint)) {
            Aim::SetMultiPoint(multiPoint);
        }
        if (multiPoint) {
            if (Widgets::SliderFloat("Multipoint scale", &multiPointScale, 0.0f, 100.0f, "%.0f%%")) {
                Aim::SetMultiPointScale(multiPointScale);
            }
        }
        Widgets::EndCard();
    }

    static void DrawTriggerCard() {
        bool enabled = Triggerbot::IsEnabled();
        int key = Triggerbot::GetKey();
        bool teamCheck = Triggerbot::GetTeamCheck();

        Widgets::BeginCard("TRIGGERBOT", 3);

        if (Widgets::Toggle("Enabled", &enabled)) {
            Triggerbot::SetEnabled(enabled);
        }
        if (Widgets::Keybind("Trigger key", &key)) {
            Triggerbot::SetKey(key);
        }
        if (Widgets::Toggle("Team check", &teamCheck)) {
            Triggerbot::SetTeamCheck(teamCheck);
        }

        Widgets::EndCard();
    }

    static void DrawTriggerHitboxCard() {
        uint32_t hitboxes = Triggerbot::GetHitboxes();

        Widgets::BeginCard("HITBOXES", 1);
        DrawHitboxDropdown("##trigger_hb", &hitboxes, [](uint32_t mask) { Triggerbot::SetHitboxes(mask); });
        Widgets::EndCard();
    }

    static void DrawTriggerTimingCard() {
        int delay = Triggerbot::GetDelayMs();

        Widgets::BeginCard("TIMING", 2);
        if (Widgets::SliderInt("On-target ms", &delay, 0, 1000)) {
            Triggerbot::SetDelayMs(delay);
        }
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + Style::RowInnerPad);
        ImGui::SetNextItemWidth(120);
        if (ImGui::InputInt("##delay_input", &delay, 10, 100)) {
            Triggerbot::SetDelayMs(delay);
        }
        Widgets::EndCard();
    }

    static void DrawAimSubTab() {
        const float totalW = ImGui::GetContentRegionAvail().x;
        const float gap = 10.0f;
        const float colW = (totalW - gap) * 0.5f;

        ImGui::BeginChild("##aim_col_left", ImVec2(colW, 0), false,
            ImGuiWindowFlags_NoScrollWithMouse);
        Widgets::SmoothScroll();
        DrawAimCard();
        DrawRcsCard();
        ImGui::EndChild();

        ImGui::SameLine(0, gap);

        ImGui::BeginChild("##aim_col_right", ImVec2(colW, 0), false,
            ImGuiWindowFlags_NoScrollWithMouse);
        Widgets::SmoothScroll();
        DrawAimTargetingCard();
        DrawAimHitboxCard();
        ImGui::EndChild();
    }

    static void DrawTriggerSubTab() {
        const float totalW = ImGui::GetContentRegionAvail().x;
        const float gap = 10.0f;
        const float colW = (totalW - gap) * 0.5f;

        ImGui::BeginChild("##trigger_col_left", ImVec2(colW, 0), false,
            ImGuiWindowFlags_NoScrollWithMouse);
        Widgets::SmoothScroll();
        DrawTriggerCard();
        ImGui::EndChild();

        ImGui::SameLine(0, gap);

        ImGui::BeginChild("##trigger_col_right", ImVec2(colW, 0), false,
            ImGuiWindowFlags_NoScrollWithMouse);
        Widgets::SmoothScroll();
        DrawTriggerHitboxCard();
        DrawTriggerTimingCard();
        ImGui::EndChild();
    }

    static void DrawLegitTab() {
        DrawSubTabBar(kLegitSubTabs, IM_ARRAYSIZE(kLegitSubTabs), &g_legitSubTab);

        switch (g_legitSubTab) {
        case 0: DrawAimSubTab();     break;
        case 1: DrawTriggerSubTab(); break;
        }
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
        DrawGlowEditor("glow", kChamsTargetNames, IM_ARRAYSIZE(kChamsTargetNames), 0, &target);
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

        Widgets::BeginCard("WEAPON", 3);

        if (Widgets::Toggle("Enabled", &enabled)) {
            Esp::SetWeaponEnabled(enabled);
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
                ImGui::GetColorU32(ImVec4(1, 1, 1, 0.030f)), 4.0f);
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

    static void DrawVisualsTab() {
        DrawSubTabBar(kVisualsSubTabs, IM_ARRAYSIZE(kVisualsSubTabs), &g_visualsSubTab);

        switch (g_visualsSubTab) {
        case 0: DrawChamsCard();        break;
        case 1: DrawGlowCard();         break;
        case 2: DrawEspSubTab();        break;
        case 3: DrawInfoSubTab();       break;
        case 4: DrawBacktrackSubTab();  break;
        case 5: DrawItemsTab();         break;
        }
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

    static void DrawWorldTab() {
        DrawSubTabBar(kWorldSubTabs, IM_ARRAYSIZE(kWorldSubTabs), &g_worldSubTab);

        switch (g_worldSubTab) {
        case 0: DrawWorldEffectsTab(); break;
        case 1: GrenadeHelper::DrawMenu(); break;
        }
    }

    static void DrawFovCircleCard() {
        bool enabled = Esp::IsFovCircleEnabled();
        float color[4];
        memcpy(color, Esp::GetFovCircleColor(), sizeof(color));
        float fov = Aim::GetFov();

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

    static void DrawMovementCard() {
        bool bhop = Movement::IsBhop();

        Widgets::BeginCard("MOVEMENT", 1);

        if (Widgets::Toggle("Bunny hop", &bhop)) {
            Movement::SetBhop(bhop);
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

    static void DrawMiscTab() {
        const float totalW = ImGui::GetContentRegionAvail().x;
        const float gap = 10.0f;
        const float colW = (totalW - gap) * 0.5f;

        ImGui::BeginChild("##misc_col_left", ImVec2(colW, 0), false,
            ImGuiWindowFlags_NoScrollWithMouse);
        Widgets::SmoothScroll();

        DrawMovementCard();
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
        DrawSpotifyCard();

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

        if (preview) {
            const float regionH = height * 0.72f;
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

        draw->AddRectFilled(ImVec2(pos.x + 7.0f, pos.y + height * 0.72f),
            ImVec2(pos.x + width - 7.0f, pos.y + height * 0.72f + 2.0f), accent);

        const ImU32 titleColor = ImGui::GetColorU32(hovered ? Style::Text : Style::TextMuted);
        ClippedText(draw, ImVec2(pos.x + 7.0f, pos.y + height * 0.72f + 6.0f),
            width - 14.0f, titleColor, title);

        if (subtitle && subtitle[0]) {
            const ImU32 subtitleColor = ImGui::GetColorU32(Style::TextDim);
            ClippedText(draw, ImVec2(pos.x + 7.0f, pos.y + height * 0.72f + 20.0f),
                width - 14.0f, subtitleColor, subtitle);
        }

        if (selected) {
            draw->AddRect(pos, ImVec2(pos.x + width, pos.y + height),
                ImGui::GetColorU32(Style::Accent), rounding, 0, 1.6f);
        }

        ImGui::PopID();
        return clicked;
    }

    static void DrawGloveSection(int team, int& browsing, char* finishSearch,
        float gap, int columns, float cardWidth, float cardHeight, float searchWidth,
        float contentWidth) {
        const int gloveCount = GloveCatalog::Count();
        const int baseDef = team == Gloves::kTeamCT ? 5029 : 5028;

        if (browsing < 0) {
            int shown = 0;
            {
                const bool noneSelected = Gloves::GetEntry(team).model <= 0;
                void* nonePreview = SkinPreview::BaseTextureFor(baseDef);
                if (shown % columns != 0) ImGui::SameLine(0, gap);
                if (InventoryCard("glove_none", "No gloves", "default arms",
                        IM_COL32(150, 150, 160, 255), noneSelected, cardWidth, cardHeight, nonePreview)) {
                    Gloves::ResetEntry(team);
                }
                shown++;
            }

            for (int i = 0; i < gloveCount; i++) {
                const GloveCatalog::Glove& glove = GloveCatalog::At(i);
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
                    preview = SkinPreview::BaseTextureFor(baseDef);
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

                if (shown % columns != 0) ImGui::SameLine(0, gap);

                char cardId[32];
                snprintf(cardId, sizeof(cardId), "glove_%d", i);
                if (InventoryCard(cardId, glove.name, subtitle, RarityColor(rarity), selected,
                        cardWidth, cardHeight, preview)) {
                    Gloves::SetModel(team, glove.defIndex);
                    browsing = i;
                }
                shown++;
            }

            return;
        }

        if (browsing >= gloveCount) browsing = 0;
        const GloveCatalog::Glove& glove = GloveCatalog::At(browsing);
        Gloves::Entry entry = Gloves::GetEntry(team);

        const ImVec2 browserAnchor = ImGui::GetCursorScreenPos();

        if (ChipButton("BACK", false, 56.0f)) {
            browsing = -1;
            return;
        }

        ImGui::SetCursorScreenPos(ImVec2(browserAnchor.x + 66.0f,
            browserAnchor.y + (26.0f - ImGui::GetTextLineHeight()) * 0.5f));
        ImGui::TextColored(Style::Text, "%s", glove.name);

        PushCompactFieldStyle();
        const float finishFieldHeight = ImGui::GetFrameHeight();
        ImGui::SetCursorScreenPos(ImVec2(browserAnchor.x + contentWidth - searchWidth,
            browserAnchor.y + (26.0f - finishFieldHeight) * 0.5f));
        ImGui::SetNextItemWidth(searchWidth);
        ImGui::InputTextWithHint("##glove_search", "search...", finishSearch, 64);
        PopCompactFieldStyle();

        ImGui::SetCursorScreenPos(ImVec2(browserAnchor.x, browserAnchor.y + 26.0f));
        ImGui::Dummy(ImVec2(0, 6));

        Widgets::BeginCard("FINISH OPTIONS", 2);
        if (Widgets::SliderFloat("Wear", &entry.wear, 0.0f, 1.0f, "%.4f")) {
            Gloves::SetWear(team, entry.wear);
        }
        if (Widgets::SliderInt("Seed", &entry.seed, 0, 1000)) {
            Gloves::SetSeed(team, entry.seed);
        }
        Widgets::EndCard();

        ImGui::Dummy(ImVec2(0, 8));

        int shown = 0;
        if (!finishSearch[0]) {
            const bool noneSelected = entry.kit <= 0;
            void* nonePreview = nullptr;
            if (GloveCatalog::KitCount(browsing) > 0) {
                nonePreview = SkinPreview::TextureFor(glove.defIndex, GloveCatalog::KitAt(browsing, 0).id);
            }
            if (!nonePreview) nonePreview = SkinPreview::BaseTextureFor(baseDef);
            if (InventoryCard("glove_finish_none", "No finish", "default finish",
                    IM_COL32(150, 150, 160, 255), noneSelected, cardWidth, cardHeight, nonePreview)) {
                Gloves::SetKit(team, 0);
                entry = Gloves::GetEntry(team);
            }
            shown++;
        }

        const int kitCount = GloveCatalog::KitCount(browsing);
        for (int k = 0; k < kitCount; k++) {
            const GloveCatalog::Kit& kit = GloveCatalog::KitAt(browsing, k);
            if (!ContainsNoCase(kit.name, finishSearch)) continue;

            if (shown % columns != 0) ImGui::SameLine(0, gap);

            char cardId[32];
            snprintf(cardId, sizeof(cardId), "glove_kit_%d", kit.id);

            void* preview = SkinPreview::TextureFor(glove.defIndex, kit.id);
            if (!preview) preview = SkinPreview::BaseTextureFor(baseDef);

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

    static void DrawAgentSection(int team, char* search,
        float gap, int columns, float cardWidth, float cardHeight) {
        int shown = 0;

        {
            const bool noneSelected = Agents::GetDef(team) <= 0;
            const char* nonePath = team == Agents::kTeamCT
                ? "panorama/images/econ/characters/customplayer_ctm_sas_png.vtex_c"
                : "panorama/images/econ/characters/customplayer_tm_phoenix_png.vtex_c";
            void* nonePreview = SkinPreview::TextureByPath(nonePath);

            if (shown % columns != 0) ImGui::SameLine(0, gap);
            if (InventoryCard("agent_none", "No agent", "default model",
                    IM_COL32(150, 150, 160, 255), noneSelected, cardWidth, cardHeight, nonePreview)) {
                Agents::SetDef(team, 0);
            }
            shown++;
        }

        const int count = AgentCatalog::Count();
        for (int i = 0; i < count; i++) {
            const AgentCatalog::Agent& agent = AgentCatalog::At(i);
            if (agent.team != team) continue;
            if (!ContainsNoCase(agent.name, search)) continue;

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

            if (shown % columns != 0) ImGui::SameLine(0, gap);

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

    static void DrawSkinsTab() {
        static int team = 2;
        static int category = 0;
        static int browsing = -1;
        static int gloveBrowsing = -1;
        static char weaponSearch[64] = "";
        static char finishSearch[64] = "";
        static char agentSearch[64] = "";

        const int weaponCount = SkinCatalog::WeaponCount();
        const float contentWidth = ImGui::GetContentRegionAvail().x;
        const float gap = 8.0f;
        const int columns = contentWidth > 760.0f ? 6 : 5;
        const float cardWidth = floorf((contentWidth - gap * (columns - 1)) / (float)columns);
        const float cardHeight = floorf(cardWidth * 0.88f);
        const float searchWidth = 170.0f;

        bool enabled = category == 0 ? Skins::IsEnabled()
            : category == 1 ? Gloves::IsEnabled()
            : Agents::IsEnabled();

        const ImVec2 rowAnchor = ImGui::GetCursorScreenPos();
        const float rowRight = rowAnchor.x + contentWidth;
        const float chipHeight = 26.0f;

        const int previousTeam = team;
        const int previousCategory = category;
        if (ChipButton("T", team == 2, 46.0f)) team = 2;
        ImGui::SameLine(0, 6.0f);
        if (ChipButton("CT", team == 3, 46.0f)) team = 3;
        ImGui::SameLine(0, 10.0f);
        if (ChipButton("Weapons", category == 0, 74.0f)) category = 0;
        ImGui::SameLine(0, 6.0f);
        if (ChipButton("Gloves", category == 1, 66.0f)) category = 1;
        ImGui::SameLine(0, 6.0f);
        if (ChipButton("Agents", category == 2, 66.0f)) category = 2;
        ImGui::SameLine(0, 10.0f);
        if (ChipButton(enabled ? "ENABLED" : "DISABLED", enabled, 86.0f)) {
            if (category == 0) Skins::SetEnabled(!enabled);
            else if (category == 1) Gloves::SetEnabled(!enabled);
            else Agents::SetEnabled(!enabled);
        }

        if (category == 0) {
            PushCompactFieldStyle();
            const float fieldHeight = ImGui::GetFrameHeight();
            ImGui::SetCursorScreenPos(ImVec2(rowRight - searchWidth,
                rowAnchor.y + (chipHeight - fieldHeight) * 0.5f));
            ImGui::SetNextItemWidth(searchWidth);
            ImGui::InputTextWithHint("##skin_search", "search...", weaponSearch, sizeof(weaponSearch));
            PopCompactFieldStyle();
        }
        else if (category == 2) {
            PushCompactFieldStyle();
            const float fieldHeight = ImGui::GetFrameHeight();
            ImGui::SetCursorScreenPos(ImVec2(rowRight - searchWidth,
                rowAnchor.y + (chipHeight - fieldHeight) * 0.5f));
            ImGui::SetNextItemWidth(searchWidth);
            ImGui::InputTextWithHint("##agent_search", "search...", agentSearch, sizeof(agentSearch));
            PopCompactFieldStyle();
        }

        if (team != previousTeam || category != previousCategory) {
            browsing = -1;
            gloveBrowsing = -1;
        }
        if (category != previousCategory) {
            weaponSearch[0] = '\0';
            finishSearch[0] = '\0';
            agentSearch[0] = '\0';
        }

        ImGui::SetCursorScreenPos(ImVec2(rowAnchor.x, rowAnchor.y + chipHeight));
        ImGui::Dummy(ImVec2(0, 8));

        if (category == 1) {
            DrawGloveSection(team, gloveBrowsing, finishSearch, gap, columns,
                cardWidth, cardHeight, searchWidth, contentWidth);
            return;
        }

        if (category == 2) {
            DrawAgentSection(team, agentSearch, gap, columns, cardWidth, cardHeight);
            return;
        }

        if (browsing < 0) {
            int shown = 0;
            for (int i = 0; i < weaponCount; i++) {
                const SkinCatalog::Weapon& weapon = SkinCatalog::WeaponAt(i);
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

                if (shown % columns != 0) ImGui::SameLine(0, gap);

                char cardId[32];
                snprintf(cardId, sizeof(cardId), "weapon_%d", i);
                if (InventoryCard(cardId, weapon.name, subtitle, accent, entry.kit > 0, cardWidth, cardHeight,
                        WeaponEntryPreview(i, entry))) {
                    browsing = i;
                }

                shown++;
            }

            if (shown == 0) {
                Widgets::TextMuted("no weapons match this loadout");
            }

            return;
        }

        if (browsing >= weaponCount) browsing = 0;
        const SkinCatalog::Weapon& weapon = SkinCatalog::WeaponAt(browsing);
        Skins::Entry entry = Skins::GetEntry(browsing, team);

        const ImVec2 browserAnchor = ImGui::GetCursorScreenPos();

        if (ChipButton("BACK", false, 56.0f)) {
            browsing = -1;
            return;
        }

        ImGui::SetCursorScreenPos(ImVec2(browserAnchor.x + 66.0f,
            browserAnchor.y + (26.0f - ImGui::GetTextLineHeight()) * 0.5f));
        ImGui::TextColored(Style::Text, "%s", weapon.name);

        PushCompactFieldStyle();
        const float finishFieldHeight = ImGui::GetFrameHeight();
        ImGui::SetCursorScreenPos(ImVec2(browserAnchor.x + contentWidth - searchWidth,
            browserAnchor.y + (26.0f - finishFieldHeight) * 0.5f));
        ImGui::SetNextItemWidth(searchWidth);
        ImGui::InputTextWithHint("##finish_search", "search...", finishSearch, sizeof(finishSearch));
        PopCompactFieldStyle();

        ImGui::SetCursorScreenPos(ImVec2(browserAnchor.x, browserAnchor.y + 26.0f));
        ImGui::Dummy(ImVec2(0, 6));

        const bool knifeBrowsing = browsing == SkinCatalog::FindWeapon(500);

        Widgets::BeginCard("FINISH OPTIONS", knifeBrowsing ? 5 : 4);
        if (knifeBrowsing) {
            const int modelCount = KnifeCatalog::Count() + 1;
            const char* modelNames[32] = {};
            modelNames[0] = "Default (held knife)";
            int modelSel = 0;
            for (int i = 0; i < KnifeCatalog::Count(); i++) {
                modelNames[i + 1] = KnifeCatalog::At(i).name;
                if (KnifeCatalog::At(i).defIndex == entry.model) modelSel = i + 1;
            }
            if (Widgets::Combo("Knife filter", &modelSel, modelNames, modelCount)) {
                Skins::SetModel(browsing, team,
                    modelSel == 0 ? 0 : KnifeCatalog::At(modelSel - 1).defIndex);
                entry = Skins::GetEntry(browsing, team);
            }
        }
        if (Widgets::SliderFloat("Wear", &entry.wear, 0.0f, 1.0f, "%.4f")) {
            Skins::SetWear(browsing, team, entry.wear);
        }
        if (Widgets::SliderInt("Seed", &entry.seed, 0, 1000)) {
            Skins::SetSeed(browsing, team, entry.seed);
        }
        bool statTrak = entry.statTrak > 0;
        if (Widgets::Toggle("StatTrak", &statTrak)) {
            Skins::SetStatTrak(browsing, team, statTrak ? 1 : -1);
        }
        int kills = entry.statTrak > 0 ? entry.statTrak : 1;
        if (statTrak) {
            if (Widgets::SliderInt("Kills", &kills, 1, 9999)) {
                Skins::SetStatTrak(browsing, team, kills);
            }
        }
        else {
            const float rowH = Style::RowHeight;
            const float textH = ImGui::GetTextLineHeight();
            const ImVec2 pos = ImGui::GetCursorScreenPos();
            ImGui::Dummy(ImVec2(0.0f, rowH));
            ImGui::GetWindowDrawList()->AddText(
                ImVec2(pos.x + Style::RowInnerPad, pos.y + rowH * 0.5f - textH * 0.5f),
                ImGui::GetColorU32(Style::TextDim), "statTrak disabled");
        }
        Widgets::EndCard();

        ImGui::Dummy(ImVec2(0, 8));

        int shown = 0;
        if (!finishSearch[0]) {
            const bool noneSelected = entry.kit <= 0;
            const int noneDef = knifeBrowsing && entry.model > 0 ? entry.model : weapon.defIndex;
            void* nonePreview = noneDef > 0 ? SkinPreview::BaseTextureFor(noneDef) : nullptr;
            if (InventoryCard("finish_none", "No skin", "default finish",
                    IM_COL32(150, 150, 160, 255), noneSelected, cardWidth, cardHeight, nonePreview)) {
                Skins::ResetEntry(browsing, team);
                entry = Skins::GetEntry(browsing, team);
            }
            shown++;
        }

        const int kitCount = knifeBrowsing
            ? (entry.model > 0 ? KnifeKits::KitCount(entry.model) : 0)
            : SkinCatalog::KitCount(browsing);
        for (int k = 0; k < kitCount; k++) {
            const SkinCatalog::Kit* kitPtr = nullptr;
            if (knifeBrowsing) {
                const int kitIndex = SkinCatalog::FindKit(browsing, KnifeKits::KitIdAt(entry.model, k));
                if (kitIndex >= 0) kitPtr = &SkinCatalog::KitAt(browsing, kitIndex);
            }
            else {
                kitPtr = &SkinCatalog::KitAt(browsing, k);
            }
            if (!kitPtr) continue;
            const SkinCatalog::Kit& kit = *kitPtr;
            if (!ContainsNoCase(kit.name, finishSearch)) continue;

            if (shown % columns != 0) ImGui::SameLine(0, gap);

            char cardId[32];
            snprintf(cardId, sizeof(cardId), "kit_%d", kit.id);

            const int previewDef = knifeBrowsing ? entry.model : weapon.defIndex;
            void* preview = previewDef > 0 ? SkinPreview::TextureFor(previewDef, kit.id) : nullptr;
            if (!preview && previewDef > 0) preview = SkinPreview::BaseTextureFor(previewDef);

            if (InventoryCard(cardId, kit.name, kit.legacy ? "legacy model" : "new model",
                    RarityColor(kit.rarity), entry.kit == kit.id, cardWidth, cardHeight, preview)) {
                Skins::SetKit(browsing, team, kit.id);
                entry = Skins::GetEntry(browsing, team);
            }

            shown++;
        }

        if (knifeBrowsing && entry.model <= 0) {
            Widgets::TextMuted("pick a knife model to list its finishes");
        }
        else if (shown == 0) {
            Widgets::TextMuted("no finishes match your search");
        }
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
        float accent[4] = { Style::Accent.x, Style::Accent.y, Style::Accent.z, 1.0f };

        Widgets::BeginCard("MENU", 3);
        if (Widgets::Keybind("Menu key", &menuKey)) {
            SetMenuKey(menuKey);
        }
        if (Widgets::Keybind("Unload key", &unloadKey)) {
            SetUnloadKey(unloadKey);
        }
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
                        ImGui::GetColorU32(ImVec4(1, 1, 1, 0.04f)), 4.0f);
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

    static const char* kTabTitles[] = {
        "Legit", "Visuals", "World", "Misc", "Skins", "Fun", "Config"
    };
    static const char* kTabSubtitles[] = {
        "aim assist", "visual effects", "world effects", "movement & utility",
        "weapon finishes", "cards & roulette", "settings"
    };

    static ImGuiWindow* g_rootWindow = nullptr;

    static void DrawWindowShadow(ImVec2 pos, ImVec2 size) {
        ImDrawList* d = ImGui::GetBackgroundDrawList();
        for (int i = 10; i >= 1; i--) {
            const float pad = (float)i;
            const float alpha = 0.045f * (1.0f - (float)i / 11.0f);
            d->AddRectFilled(
                ImVec2(pos.x - pad, pos.y - pad + 2.0f),
                ImVec2(pos.x + size.x + pad, pos.y + size.y + pad + 2.0f),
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
            ImGui::GetColorU32(Style::Border), 1.0f);

        ImGui::SetCursorScreenPos(ImVec2(pos.x, pos.y + headerH + 6.0f));
        ImGui::PopID();
    }

    void Draw(float alpha) {
        ImGui::PushStyleVar(ImGuiStyleVar_Alpha, alpha);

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
        rootDraw->AddRect(
            ImVec2(winPos.x + 0.5f, winPos.y + 0.5f),
            ImVec2(winPos.x + winSize.x - 0.5f, winPos.y + winSize.y - 0.5f),
            ImGui::GetColorU32(ImVec4(Style::Border.x, Style::Border.y, Style::Border.z, 0.9f)),
            Style::Rounding, 0, 1.0f);

        const ImVec4 accent = Style::Accent;
        rootDraw->AddRectFilledMultiColor(
            ImVec2(winPos.x + Style::Rounding, winPos.y + 1.0f),
            ImVec2(winPos.x + winSize.x - Style::Rounding, winPos.y + 2.0f),
            ImGui::GetColorU32(ImVec4(accent.x, accent.y, accent.z, 0.45f)),
            ImGui::GetColorU32(ImVec4(accent.x, accent.y, accent.z, 0.04f)),
            ImGui::GetColorU32(ImVec4(accent.x, accent.y, accent.z, 0.04f)),
            ImGui::GetColorU32(ImVec4(accent.x, accent.y, accent.z, 0.45f)));

        ImGui::BeginChild("##sidebar", ImVec2(Style::SidebarWidth, 0), false);
        {
            const float sidePad = 14.0f;
            ImDrawList* sd = ImGui::GetWindowDrawList();
            const float sideW = ImGui::GetContentRegionAvail().x;

            ImGui::Dummy(ImVec2(0, 2));

            const ImVec2 logoStart = ImGui::GetCursorScreenPos();
            ImGui::Dummy(ImVec2(0, 58));

            const float logoX = logoStart.x + sidePad + 6.0f;
            const float logoY = logoStart.y + 22.0f;

            sd->AddQuadFilled(
                ImVec2(logoX, logoY - 6.0f),
                ImVec2(logoX + 6.0f, logoY),
                ImVec2(logoX, logoY + 6.0f),
                ImVec2(logoX - 6.0f, logoY),
                ImGui::GetColorU32(accent));

            ImGui::PushFont(Style::Title());
            const ImVec2 brandSize = ImGui::CalcTextSize("LAVENDER");
            sd->AddText(Style::Title(), 18.0f,
                ImVec2(logoX + 15.0f, logoY - brandSize.y * 0.5f),
                ImGui::GetColorU32(Style::Text), "LAVENDER");
            ImGui::PopFont();

            if (Style::Regular()) {
                sd->AddText(Style::Regular(), 11.0f,
                    ImVec2(logoStart.x + sidePad, logoY + 16.0f),
                    ImGui::GetColorU32(Style::TextDim), "legit cheat");
            }

            ImVec2 divPos = ImGui::GetCursorScreenPos();
            sd->AddLine(
                ImVec2(divPos.x + sidePad, divPos.y),
                ImVec2(divPos.x + sideW - sidePad, divPos.y),
                ImGui::GetColorU32(Style::Border), 1.0f);

            ImGui::Dummy(ImVec2(0, 12));

            for (int i = 0; i < 7; i++) {
                Widgets::SidebarItem(kTabTitles[i], kTabSubtitles[i], &g_activeTab, i);
            }

            const float footerH = 64.0f;
            const float footerY = ImGui::GetWindowHeight() - footerH;
            const float footerGap = footerY - ImGui::GetCursorPosY();
            if (footerGap > 0.0f) {
                ImGui::Dummy(ImVec2(0, footerGap));
            }

            const ImVec2 footerPos = ImGui::GetCursorScreenPos();
            sd->AddLine(
                ImVec2(footerPos.x + sidePad, footerPos.y),
                ImVec2(footerPos.x + sideW - sidePad, footerPos.y),
                ImGui::GetColorU32(Style::Border), 1.0f);

            if (Style::Regular()) {
                char cfgLabel[96];
                snprintf(cfgLabel, sizeof(cfgLabel), "config  %s",
                    ConfigManager::GetCurrentName().c_str());

                char keyName[32];
                Widgets::KeyName(GetUnloadKey(), keyName, sizeof(keyName));

                char keyLabel[48];
                snprintf(keyLabel, sizeof(keyLabel), "unload  %s", keyName);

                sd->AddText(Style::Regular(), 12.0f,
                    ImVec2(footerPos.x + sidePad + 4.0f, footerPos.y + 14.0f),
                    ImGui::GetColorU32(Style::TextMuted), cfgLabel);
                sd->AddText(Style::Regular(), 12.0f,
                    ImVec2(footerPos.x + sidePad + 4.0f, footerPos.y + 34.0f),
                    ImGui::GetColorU32(Style::TextDim), keyLabel);
            }

            ImGui::Dummy(ImVec2(0, footerH - 6.0f));
        }
        ImGui::EndChild();

        ImGui::SameLine();

        ImGui::PushStyleColor(ImGuiCol_ChildBg, Style::Panel);
        ImGui::BeginChild("##content", ImVec2(0, 0), false,
            ImGuiWindowFlags_NoScrollWithMouse);
        {
            Widgets::SmoothScroll();
            ImGui::Dummy(ImVec2(0, 4));
            DrawContentHeader(kTabTitles[g_activeTab], kTabSubtitles[g_activeTab]);
            switch (g_activeTab) {
            case 0: DrawLegitTab();   break;
            case 1: DrawVisualsTab(); break;
            case 2: DrawWorldTab();   break;
            case 3: DrawMiscTab();    break;
            case 4: DrawSkinsTab();   break;
            case 5: Minigames::DrawMenu(); break;
            case 6: DrawConfigTab();  break;
            }
        }
        ImGui::EndChild();
        ImGui::PopStyleColor();

        ImGui::End();
        ImGui::PopStyleVar();
    }

}
