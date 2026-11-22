#include "pch.h"
#include "Esp.h"
#include "../../combat/CombatShared.h"
#include "../../combat/legit/Legit.h"
#include "../../../../config/OffsetConfig.h"
#include "../../../../render/Renderer.h"
#include "imgui.h"
#include "imgui_internal.h"
#include <cfloat>
#include <cstdio>
#include <cmath>

namespace Esp {

    static volatile LONG g_enabled = 0;
    static volatile LONG g_teamCheck = 1;

    static volatile LONG g_boxEnabled = 1;
    static volatile LONG g_boxStyle = 1;
    static volatile LONG g_boxFill = 0;
    static volatile LONG g_boxOutline = 1;
    static volatile LONG g_boxCornerLength = 8;

    static float g_boxVisibleColor[4] = { 0.659f, 0.333f, 0.969f, 1.00f };
    static float g_boxOccludedColor[4] = { 1.000f, 0.400f, 0.400f, 1.00f };
    static float g_boxFillColor[4] = { 0.659f, 0.333f, 0.969f, 0.25f };

    static volatile LONG g_healthEnabled = 0;
    static volatile LONG g_healthPosition = 0;
    static volatile LONG g_healthStyle = 0;
    static float g_healthColor[4] = { 0.659f, 0.333f, 0.969f, 1.00f };
    static float g_healthLowColor[4] = { 1.00f, 0.25f, 0.25f, 1.00f };
    static float g_healthHighColor[4] = { 0.30f, 1.00f, 0.30f, 1.00f };
    static volatile LONG g_healthShowValue = 1;
    static volatile LONG g_healthThickness = 3;

    static volatile LONG g_ammoEnabled = 0;
    static volatile LONG g_ammoPosition = 2;
    static float g_ammoColor[4] = { 1.00f, 1.00f, 1.00f, 1.00f };
    static volatile LONG g_ammoShowValue = 1;
    static volatile LONG g_ammoThickness = 3;

    static volatile LONG g_nameEnabled = 0;
    static volatile LONG g_namePosition = 0;
    static float g_nameColor[4] = { 1.00f, 1.00f, 1.00f, 1.00f };
    static float g_nameOccludedColor[4] = { 0.850f, 0.500f, 0.500f, 1.00f };

    static volatile LONG g_skeletonEnabled = 0;
    static float g_skeletonColor[4] = { 0.659f, 0.333f, 0.969f, 1.00f };
    static float g_skeletonOccludedColor[4] = { 1.000f, 0.400f, 0.400f, 1.00f };
    static float g_skeletonThickness = 1.5f;
    static volatile LONG g_skeletonDebug = 0;

    static volatile LONG g_fovCircleEnabled = 0;
    static float g_fovCircleColor[4] = { 0.659f, 0.333f, 0.969f, 0.85f };

    static volatile LONG g_weaponEnabled = 0;
    static volatile LONG g_weaponIconMode = 0;
    static float g_weaponColor[4] = { 1.00f, 1.00f, 1.00f, 1.00f };
    static float g_weaponOccludedColor[4] = { 0.850f, 0.500f, 0.500f, 1.00f };

    static volatile LONG g_flagsEnabled = 0;
    static volatile LONG g_flags = (1 << 1) | (1 << 7);

    static volatile LONG g_oofEnabled = 0;
    static float g_oofRadiusX = 200.0f;
    static float g_oofRadiusY = 200.0f;
    static float g_oofWidth = 20.0f;
    static float g_oofHeight = 15.0f;
    static float g_oofVisibleColor[4] = { 1.000f, 0.671f, 0.918f, 1.00f };
    static float g_oofOccludedColor[4] = { 0.678f, 0.753f, 1.000f, 1.00f };

    static volatile LONG g_itemOverlayEnabled = 0;
    static volatile LONG g_itemOverlayText = 1;
    static volatile LONG g_itemOverlayDistance = 1;
    static float g_itemOverlayMaxDistance = 30.0f;
    static float g_itemOverlayColor[4] = { 1.00f, 1.00f, 1.00f, 1.00f };

    static volatile LONG g_spectatorListEnabled = 0;
    static float g_spectatorListColor[4] = { 0.659f, 0.333f, 0.969f, 1.00f };
    static float g_spectatorListPos[2] = { -1.0f, -1.0f };
    static bool g_spectatorDragging = false;
    static ImVec2 g_spectatorDragOffset(0.0f, 0.0f);

    enum InfoFlag : uint32_t {
        FlagMoney = 1 << 0,
        FlagArmor = 1 << 1,
        FlagKit = 1 << 2,
        FlagScoped = 1 << 3,
        FlagDefusing = 1 << 4,
        FlagFlashed = 1 << 5,
        FlagPing = 1 << 6,
        FlagDistance = 1 << 7,
        FlagCount = 8
    };

    struct Bounds {
        float minX;
        float minY;
        float maxX;
        float maxY;
    };

    struct SideOffsets {
        float left;
        float right;
        float top;
        float bottom;
    };

    static int ReadTeam(uintptr_t entity) {
        __try {
            return *reinterpret_cast<int*>(entity + OffsetConfig::fields.m_iTeamNum);
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
            return 0;
        }
    }

    static bool ReadCollisionBounds(uintptr_t pawn, float* mins, float* maxs) {
        __try {
            const uintptr_t collision = *reinterpret_cast<uintptr_t*>(
                pawn + OffsetConfig::fields.m_pCollision);
            if (collision < 0x10000) return false;

            mins[0] = *reinterpret_cast<float*>(collision + OffsetConfig::fields.m_vecMins + 0);
            mins[1] = *reinterpret_cast<float*>(collision + OffsetConfig::fields.m_vecMins + 4);
            mins[2] = *reinterpret_cast<float*>(collision + OffsetConfig::fields.m_vecMins + 8);
            maxs[0] = *reinterpret_cast<float*>(collision + OffsetConfig::fields.m_vecMaxs + 0);
            maxs[1] = *reinterpret_cast<float*>(collision + OffsetConfig::fields.m_vecMaxs + 4);
            maxs[2] = *reinterpret_cast<float*>(collision + OffsetConfig::fields.m_vecMaxs + 8);
            return true;
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
            return false;
        }
    }

    static bool ComputeBounds(uintptr_t pawn, const Vec3& origin, Bounds& out) {
        if (pawn < 0x10000) return false;

        float mins[3];
        float maxs[3];
        if (!ReadCollisionBounds(pawn, mins, maxs)) return false;
        if (maxs[2] - mins[2] < 1.0f) return false;

        const Vec3 corners[8] = {
            { origin.x + mins[0], origin.y + mins[1], origin.z + mins[2] },
            { origin.x + maxs[0], origin.y + mins[1], origin.z + mins[2] },
            { origin.x + mins[0], origin.y + maxs[1], origin.z + mins[2] },
            { origin.x + maxs[0], origin.y + maxs[1], origin.z + mins[2] },
            { origin.x + mins[0], origin.y + mins[1], origin.z + maxs[2] },
            { origin.x + maxs[0], origin.y + mins[1], origin.z + maxs[2] },
            { origin.x + mins[0], origin.y + maxs[1], origin.z + maxs[2] },
            { origin.x + maxs[0], origin.y + maxs[1], origin.z + maxs[2] },
        };

        float minX = FLT_MAX;
        float minY = FLT_MAX;
        float maxX = -FLT_MAX;
        float maxY = -FLT_MAX;
        int valid = 0;

        for (int i = 0; i < 8; i++) {
            Vec3 screen;
            if (CombatShared::WorldToScreen(corners[i], screen)) {
                if (screen.x < minX) minX = screen.x;
                if (screen.y < minY) minY = screen.y;
                if (screen.x > maxX) maxX = screen.x;
                if (screen.y > maxY) maxY = screen.y;
                valid++;
            }
        }

        if (valid < 6) return false;
        if (maxX - minX < 1.0f || maxY - minY < 1.0f) return false;
        if (maxX - minX > 2000.0f || maxY - minY > 2000.0f) return false;

        out.minX = minX;
        out.minY = minY;
        out.maxX = maxX;
        out.maxY = maxY;
        return true;
    }

    static ImU32 ToU32(const float c[4]) {
        return ImGui::ColorConvertFloat4ToU32(ImVec4(c[0], c[1], c[2], c[3]));
    }

    static void DrawFullBox(ImDrawList* dl, const Bounds& b, ImU32 color, float thickness) {
        dl->AddRect(ImVec2(b.minX, b.minY), ImVec2(b.maxX, b.maxY), color, 0.0f, 0, thickness);
    }

    static void DrawCornerSegment(ImDrawList* dl,
        float ax, float ay, float bx, float by,
        ImU32 color, ImU32 outlineColor, bool outlined, float thickness)
    {
        if (outlined) {
            dl->AddLine(ImVec2(ax, ay), ImVec2(bx, by), outlineColor, thickness + 2.0f);
        }
        dl->AddLine(ImVec2(ax, ay), ImVec2(bx, by), color, thickness);
    }

    static void DrawCornerBox(ImDrawList* dl, const Bounds& b,
        ImU32 color, ImU32 outlineColor, bool outlined,
        float cornerLen, float thickness)
    {
        const float x0 = b.minX;
        const float y0 = b.minY;
        const float x1 = b.maxX;
        const float y1 = b.maxY;
        const float w = x1 - x0;
        const float h = y1 - y0;
        const float cl = (std::min)(cornerLen, (std::min)(w, h) * 0.4f);

        DrawCornerSegment(dl, x0, y0, x0 + cl, y0, color, outlineColor, outlined, thickness);
        DrawCornerSegment(dl, x0, y0, x0, y0 + cl, color, outlineColor, outlined, thickness);

        DrawCornerSegment(dl, x1 - cl, y0, x1, y0, color, outlineColor, outlined, thickness);
        DrawCornerSegment(dl, x1, y0, x1, y0 + cl, color, outlineColor, outlined, thickness);

        DrawCornerSegment(dl, x0, y1 - cl, x0, y1, color, outlineColor, outlined, thickness);
        DrawCornerSegment(dl, x0, y1, x0 + cl, y1, color, outlineColor, outlined, thickness);

        DrawCornerSegment(dl, x1 - cl, y1, x1, y1, color, outlineColor, outlined, thickness);
        DrawCornerSegment(dl, x1, y1 - cl, x1, y1, color, outlineColor, outlined, thickness);
    }

    static void DrawBox(ImDrawList* dl, const Bounds& b, const CombatShared::Enemy& e) {
        const float* col = e.visible ? g_boxVisibleColor : g_boxOccludedColor;
        const ImU32 color = ToU32(col);

        if (g_boxFill != 0) {
            dl->AddRectFilled(
                ImVec2(b.minX + 1.0f, b.minY + 1.0f),
                ImVec2(b.maxX - 1.0f, b.maxY - 1.0f),
                ToU32(g_boxFillColor));
        }

        const ImU32 outlineCol = IM_COL32(0, 0, 0, 200);
        const bool outlined = (g_boxOutline != 0);

        if (g_boxStyle == 0) {
            if (outlined) {
                dl->AddRect(
                    ImVec2(b.minX - 1.0f, b.minY - 1.0f),
                    ImVec2(b.maxX + 1.0f, b.maxY + 1.0f),
                    outlineCol, 0.0f, 0, 3.0f);
            }
            DrawFullBox(dl, b, color, 1.0f);
        }
        else {
            DrawCornerBox(dl, b, color, outlineCol, outlined,
                (float)g_boxCornerLength, 1.0f);
        }
    }

    static void DrawOutlinedText(ImDrawList* dl, float x, float y, const char* text, ImU32 color) {
        dl->AddText(ImVec2(x + 1.0f, y + 1.0f), IM_COL32(0, 0, 0, 220), text);
        dl->AddText(ImVec2(x - 1.0f, y + 1.0f), IM_COL32(0, 0, 0, 220), text);
        dl->AddText(ImVec2(x + 1.0f, y - 1.0f), IM_COL32(0, 0, 0, 220), text);
        dl->AddText(ImVec2(x - 1.0f, y - 1.0f), IM_COL32(0, 0, 0, 220), text);
        dl->AddText(ImVec2(x, y), color, text);
    }

    static void DrawHealthBar(ImDrawList* dl, const Bounds& b,
        const CombatShared::Enemy& e, SideOffsets& off)
    {
        if (g_healthEnabled == 0) return;
        if (e.health <= 0) return;

        const float thickness = (float)g_healthThickness;
        const float padding = 4.0f;
        const int pos = (int)g_healthPosition;

        int hp = e.health;
        if (hp > 100) hp = 100;
        const float frac = (float)hp / 100.0f;

        const ImU32 staticCol = ToU32(g_healthColor);
        const ImU32 lowCol = ToU32(g_healthLowColor);
        const ImU32 highCol = ToU32(g_healthHighColor);
        const bool gradient = (g_healthStyle == 1);

        float barX, barY, barW, barH;
        if (pos == 0) {
            barW = thickness;
            barH = b.maxY - b.minY;
            barX = b.minX - padding - barW - off.left;
            barY = b.minY;
            off.left += barW + padding;
        }
        else if (pos == 1) {
            barW = b.maxX - b.minX;
            barH = thickness;
            barX = b.minX;
            barY = b.minY - padding - barH - off.top;
            off.top += barH + padding;
        }
        else {
            barW = b.maxX - b.minX;
            barH = thickness;
            barX = b.minX;
            barY = b.maxY + padding + off.bottom;
            off.bottom += barH + padding;
        }

        dl->AddRectFilled(ImVec2(barX, barY), ImVec2(barX + barW, barY + barH),
            IM_COL32(0, 0, 0, 140));

        if (pos == 0) {
            const float fillH = barH * frac;
            const float fy0 = barY + barH - fillH;
            const float fy1 = barY + barH;
            if (gradient) {
                dl->AddRectFilledMultiColor(
                    ImVec2(barX, fy0), ImVec2(barX + barW, fy1),
                    highCol, highCol, lowCol, lowCol);
            }
            else {
                dl->AddRectFilled(ImVec2(barX, fy0), ImVec2(barX + barW, fy1), staticCol);
            }
        }
        else {
            const float fillW = barW * frac;
            if (gradient) {
                dl->AddRectFilledMultiColor(
                    ImVec2(barX, barY), ImVec2(barX + fillW, barY + barH),
                    lowCol, highCol, highCol, lowCol);
            }
            else {
                dl->AddRectFilled(ImVec2(barX, barY), ImVec2(barX + fillW, barY + barH), staticCol);
            }
        }

        if (g_healthShowValue != 0) {
            char buf[8];
            snprintf(buf, sizeof(buf), "%d", hp);
            const ImVec2 ts = ImGui::CalcTextSize(buf);
            float tx, ty;
            if (pos == 0) {
                const float fillH = barH * frac;
                tx = barX + barW + 2.0f;
                ty = barY + barH - fillH - ts.y;
            }
            else if (pos == 1) {
                const float fillW = barW * frac;
                tx = barX + fillW - ts.x - 4.0f;
                ty = barY - ts.y - 1.0f;
            }
            else {
                const float fillW = barW * frac;
                tx = barX + fillW - ts.x - 4.0f;
                ty = barY + barH + 1.0f;
            }
            DrawOutlinedText(dl, tx, ty, buf, IM_COL32(255, 255, 255, 255));
        }
    }

    static void DrawAmmoBar(ImDrawList* dl, const Bounds& b,
        const CombatShared::Enemy& e, SideOffsets& off)
    {
        if (g_ammoEnabled == 0) return;
        if (!e.hasWeapon || e.maxAmmo <= 0) return;

        const float thickness = (float)g_ammoThickness;
        const float padding = 4.0f;
        const int pos = (int)g_ammoPosition;

        int clip = e.ammo;
        if (clip < 0) clip = 0;
        if (clip > e.maxAmmo) clip = e.maxAmmo;
        const float frac = (float)clip / (float)e.maxAmmo;

        const ImU32 color = ToU32(g_ammoColor);

        float barX, barY, barW, barH;
        if (pos == 0) {
            barW = thickness;
            barH = b.maxY - b.minY;
            barX = b.minX - padding - barW - off.left;
            barY = b.minY;
            off.left += barW + padding;
        }
        else if (pos == 1) {
            barW = b.maxX - b.minX;
            barH = thickness;
            barX = b.minX;
            barY = b.minY - padding - barH - off.top;
            off.top += barH + padding;
        }
        else {
            barW = b.maxX - b.minX;
            barH = thickness;
            barX = b.minX;
            barY = b.maxY + padding + off.bottom;
            off.bottom += barH + padding;
        }

        dl->AddRectFilled(ImVec2(barX, barY), ImVec2(barX + barW, barY + barH),
            IM_COL32(0, 0, 0, 140));

        if (pos == 0) {
            const float fillH = barH * frac;
            const float fy0 = barY + barH - fillH;
            const float fy1 = barY + barH;
            dl->AddRectFilled(ImVec2(barX, fy0), ImVec2(barX + barW, fy1), color);
        }
        else {
            const float fillW = barW * frac;
            dl->AddRectFilled(ImVec2(barX, barY), ImVec2(barX + fillW, barY + barH), color);
        }

        if (g_ammoShowValue != 0) {
            char buf[16];
            snprintf(buf, sizeof(buf), "%d", clip);
            const ImVec2 ts = ImGui::CalcTextSize(buf);
            float tx, ty;
            if (pos == 0) {
                const float fillH = barH * frac;
                tx = barX + barW + 2.0f;
                ty = barY + barH - fillH - ts.y;
            }
            else if (pos == 1) {
                const float fillW = barW * frac;
                tx = barX + fillW - ts.x - 4.0f;
                ty = barY - ts.y - 1.0f;
            }
            else {
                const float fillW = barW * frac;
                tx = barX + fillW - ts.x - 4.0f;
                ty = barY + barH + 1.0f;
            }
            DrawOutlinedText(dl, tx, ty, buf, IM_COL32(255, 255, 255, 255));
        }
    }

    static void DrawName(ImDrawList* dl, const Bounds& b,
        const CombatShared::Enemy& e, SideOffsets& off)
    {
        if (g_nameEnabled == 0) return;
        if (e.name[0] == '\0') return;

        const int pos = (int)g_namePosition;

        const ImVec2 ts = ImGui::CalcTextSize(e.name);
        const float x = b.minX + ((b.maxX - b.minX) * 0.5f) - (ts.x * 0.5f);

        float y;
        if (pos == 0) {
            y = b.minY - 2.0f - ts.y - off.top;
            off.top += ts.y + 2.0f;
        }
        else {
            y = b.maxY + 2.0f + off.bottom;
            off.bottom += ts.y + 2.0f;
        }

        const float* col = e.visible ? g_nameColor : g_nameOccludedColor;
        DrawOutlinedText(dl, x, y, e.name, ToU32(col));
    }

    enum class WeaponIcon {
        Pistol, SMG, Rifle, Shotgun, Sniper, Knife, Grenade, Zeus, Other
    };

    static bool NameHas(const char* name, const char* part) {
        return strstr(name, part) != nullptr;
    }

    static WeaponIcon IconForWeapon(const char* name) {
        if (!name || !name[0]) return WeaponIcon::Other;

        if (NameHas(name, "knife") || NameHas(name, "bayonet") || NameHas(name, "karambit") ||
            NameHas(name, "butterfly") || NameHas(name, "ursus") || NameHas(name, "huntsman") ||
            NameHas(name, "falchion") || NameHas(name, "bowie") || NameHas(name, "dagger") ||
            NameHas(name, "paracord") || NameHas(name, "nomad") || NameHas(name, "skeleton") ||
            NameHas(name, "stiletto") || NameHas(name, "m9_")) {
            return WeaponIcon::Knife;
        }
        if (NameHas(name, "zeus") || NameHas(name, "taser")) return WeaponIcon::Zeus;
        if (NameHas(name, "grenade") || NameHas(name, "flashbang") ||
            NameHas(name, "molotov") || NameHas(name, "incendiary") ||
            NameHas(name, "decoy") || NameHas(name, "smoke")) {
            return WeaponIcon::Grenade;
        }
        if (NameHas(name, "awp") || NameHas(name, "ssg08") ||
            NameHas(name, "g3sg1") || NameHas(name, "scar20")) {
            return WeaponIcon::Sniper;
        }
        if (NameHas(name, "nova") || NameHas(name, "xm1014") ||
            NameHas(name, "sawedoff") || NameHas(name, "mag7")) {
            return WeaponIcon::Shotgun;
        }
        if (NameHas(name, "mp7") || NameHas(name, "mp9") || NameHas(name, "mac10") ||
            NameHas(name, "ump45") || NameHas(name, "p90") || NameHas(name, "bizon")) {
            return WeaponIcon::SMG;
        }
        if (NameHas(name, "glock") || NameHas(name, "usp") || NameHas(name, "p2000") ||
            NameHas(name, "p250") || NameHas(name, "cz75") || NameHas(name, "deagle") ||
            NameHas(name, "fn57") || NameHas(name, "five_seven") || NameHas(name, "tec9") ||
            NameHas(name, "revolver") || NameHas(name, "dual")) {
            return WeaponIcon::Pistol;
        }
        if (NameHas(name, "ak47") || NameHas(name, "m4a1") || NameHas(name, "m4a4") ||
            NameHas(name, "galil") || NameHas(name, "famas") || NameHas(name, "sg553") ||
            NameHas(name, "aug")) {
            return WeaponIcon::Rifle;
        }
        return WeaponIcon::Other;
    }

    static void DrawWeaponIcon(ImDrawList* dl, ImVec2 p, ImU32 color, WeaponIcon kind) {
        const float x = p.x;
        const float y = p.y + 1.0f;

        switch (kind) {
        case WeaponIcon::Pistol:
            dl->AddRectFilled(ImVec2(x + 2, y + 4), ImVec2(x + 10, y + 7), color);
            dl->AddRectFilled(ImVec2(x + 9, y + 3), ImVec2(x + 14, y + 5), color);
            dl->AddTriangleFilled(ImVec2(x + 4, y + 7), ImVec2(x + 8, y + 7),
                ImVec2(x + 5, y + 12), color);
            break;
        case WeaponIcon::SMG:
            dl->AddRectFilled(ImVec2(x + 1, y + 4), ImVec2(x + 13, y + 7), color);
            dl->AddRectFilled(ImVec2(x + 13, y + 5), ImVec2(x + 17, y + 6), color);
            dl->AddTriangleFilled(ImVec2(x + 6, y + 7), ImVec2(x + 9, y + 7),
                ImVec2(x + 7, y + 11), color);
            break;
        case WeaponIcon::Rifle:
            dl->AddRectFilled(ImVec2(x + 2, y + 4), ImVec2(x + 13, y + 7), color);
            dl->AddRectFilled(ImVec2(x + 13, y + 5), ImVec2(x + 18, y + 6), color);
            dl->AddLine(ImVec2(x + 2, y + 5), ImVec2(x + 0, y + 9), color, 2.0f);
            dl->AddTriangleFilled(ImVec2(x + 8, y + 7), ImVec2(x + 11, y + 7),
                ImVec2(x + 9, y + 12), color);
            break;
        case WeaponIcon::Shotgun:
            dl->AddRectFilled(ImVec2(x + 1, y + 3), ImVec2(x + 16, y + 5), color);
            dl->AddLine(ImVec2(x + 1, y + 4), ImVec2(x - 1, y + 8), color, 2.0f);
            dl->AddRectFilled(ImVec2(x + 4, y + 6), ImVec2(x + 11, y + 7), color);
            break;
        case WeaponIcon::Sniper:
            dl->AddRectFilled(ImVec2(x + 1, y + 4), ImVec2(x + 17, y + 6), color);
            dl->AddCircle(ImVec2(x + 7, y + 2), 2.0f, color, 10, 1.5f);
            dl->AddTriangleFilled(ImVec2(x + 9, y + 6), ImVec2(x + 12, y + 6),
                ImVec2(x + 10, y + 10), color);
            break;
        case WeaponIcon::Knife:
            dl->AddTriangleFilled(ImVec2(x + 4, y + 8), ImVec2(x + 17, y + 2),
                ImVec2(x + 6, y + 6), color);
            dl->AddLine(ImVec2(x + 2, y + 11), ImVec2(x + 6, y + 7), color, 2.5f);
            break;
        case WeaponIcon::Grenade:
            dl->AddCircleFilled(ImVec2(x + 7, y + 7), 4.5f, color, 12);
            dl->AddLine(ImVec2(x + 10, y + 4), ImVec2(x + 13, y + 1), color, 1.5f);
            break;
        case WeaponIcon::Zeus:
            dl->AddRectFilled(ImVec2(x + 3, y + 5), ImVec2(x + 11, y + 8), color);
            dl->AddLine(ImVec2(x + 11, y + 5), ImVec2(x + 16, y + 2), color, 1.5f);
            dl->AddLine(ImVec2(x + 11, y + 8), ImVec2(x + 16, y + 11), color, 1.5f);
            break;
        default:
            dl->AddRectFilled(ImVec2(x + 1, y + 4), ImVec2(x + 15, y + 6), color);
            break;
        }
    }

    static void DrawWeapon(ImDrawList* dl, const Bounds& b,
        const CombatShared::Enemy& e, SideOffsets& off)
    {
        if (g_weaponEnabled == 0) return;
        if (!e.hasWeapon) return;
        if (e.weaponName[0] == '\0') return;

        const char* name = e.weaponName;
        if (strncmp(name, "weapon_", 7) == 0) name += 7;
        if (name[0] == '\0') return;

        const int mode = (int)g_weaponIconMode;
        const bool showIcon = mode != 0;
        const bool showName = mode != 1;

        const ImVec2 ts = showName ? ImGui::CalcTextSize(name) : ImVec2(0.0f, 0.0f);
        constexpr float kIconWidth = 18.0f;
        constexpr float kIconHeight = 13.0f;
        const float iconWidth = showIcon ? kIconWidth : 0.0f;
        const float gap = (showIcon && showName) ? 4.0f : 0.0f;
        const float totalWidth = iconWidth + gap + ts.x;
        const float lineHeight = showName ? ts.y : kIconHeight;

        const float x = b.minX + ((b.maxX - b.minX) * 0.5f) - (totalWidth * 0.5f);
        const float y = b.maxY + 2.0f + off.bottom;
        off.bottom += (lineHeight > kIconHeight ? lineHeight : kIconHeight) + 2.0f;

        const ImU32 color = ToU32(e.visible ? g_weaponColor : g_weaponOccludedColor);
        if (showIcon) {
            DrawWeaponIcon(dl, ImVec2(x, y), color, IconForWeapon(name));
        }
        if (showName) {
            DrawOutlinedText(dl, x + iconWidth + gap, y, name, color);
        }
    }

    static void DrawFlags(ImDrawList* dl, const Bounds& b, const CombatShared::Enemy& e) {
        if (g_flagsEnabled == 0) return;

        const LONG flags = g_flags;
        if (flags == 0) return;

        const float x = b.maxX + 4.0f;
        float y = b.minY;
        char buf[32];

        const auto drawFlag = [&](const char* text, ImU32 color) {
            DrawOutlinedText(dl, x, y, text, color);
            y += ImGui::GetTextLineHeight();
        };

        if (flags & FlagMoney) {
            snprintf(buf, sizeof(buf), "$%d", e.money);
            drawFlag(buf, IM_COL32(120, 230, 120, 255));
        }

        if ((flags & FlagArmor) && e.armor > 0) {
            drawFlag(e.hasHelmet ? "hk" : "k", IM_COL32(120, 180, 255, 255));
        }

        if ((flags & FlagKit) && e.hasDefuser) {
            drawFlag("kit", IM_COL32(120, 235, 235, 255));
        }

        if ((flags & FlagScoped) && e.isScoped) {
            drawFlag("zoom", IM_COL32(250, 220, 120, 255));
        }

        if ((flags & FlagDefusing) && e.isDefusing) {
            drawFlag("defusing", IM_COL32(250, 160, 90, 255));
        }

        if ((flags & FlagFlashed) && e.isFlashed) {
            drawFlag("flashed", IM_COL32(255, 255, 180, 255));
        }

        if (flags & FlagPing) {
            ImU32 pingColor;
            if (e.ping <= 20)      pingColor = IM_COL32(98, 217, 109, 255);
            else if (e.ping <= 50) pingColor = IM_COL32(230, 206, 137, 255);
            else if (e.ping <= 70) pingColor = IM_COL32(230, 156, 110, 255);
            else                   pingColor = IM_COL32(222, 59, 59, 255);
            snprintf(buf, sizeof(buf), "%dms", e.ping);
            drawFlag(buf, pingColor);
        }

        if (flags & FlagDistance) {
            snprintf(buf, sizeof(buf), "%.0fm", e.distance);
            drawFlag(buf, IM_COL32(235, 235, 235, 255));
        }
    }

    static bool ReadViewAngles(Vec3& out) {
        if (!OffsetConfig::globals.dwViewAngles) return false;
        __try {
            out = *reinterpret_cast<Vec3*>(OffsetConfig::globals.dwViewAngles);
            return true;
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
            return false;
        }
    }

    static void DrawOofArrow(ImDrawList* dl, const CombatShared::Enemy& e,
        const Vec3& localEye, const Vec3& viewAngles)
    {
        if (g_oofEnabled == 0) return;
        if (e.headPos.Length() < 1.0f) return;

        ImGuiIO& io = ImGui::GetIO();
        const float sw = io.DisplaySize.x;
        const float sh = io.DisplaySize.y;
        if (sw < 100.0f || sh < 100.0f) return;

        Vec3 headScreen;
        if (CombatShared::WorldToScreen(e.headPos, headScreen)) {
            if (headScreen.x >= 0.0f && headScreen.x <= sw &&
                headScreen.y >= 0.0f && headScreen.y <= sh) {
                return;
            }
        }

        const Vec3 toTarget = e.origin - localEye;
        if (toTarget.Length2D() < 1.0f) return;

        const float targetYaw = atan2f(toTarget.y, toTarget.x);
        const float viewYaw = viewAngles.y * 3.14159265f / 180.0f;
        const float angle = viewYaw - targetYaw - 1.57079632679f;

        const float rx = g_oofRadiusX;
        const float ry = g_oofRadiusY;
        const float width = g_oofWidth;
        const float height = g_oofHeight;
        if (rx < 1.0f || ry < 1.0f || width < 1.0f || height < 1.0f) return;

        const float cx = sw * 0.5f;
        const float cy = sh * 0.5f;

        const float fx = cosf(angle);
        const float fy = sinf(angle);
        const float px = -fy;
        const float py = fx;

        const float tipX = cx + fx * rx;
        const float tipY = cy + fy * ry;

        const float baseCx = tipX - fx * height;
        const float baseCy = tipY - fy * height;
        const float halfW = width * 0.5f;

        const float blX = baseCx - px * halfW;
        const float blY = baseCy - py * halfW;
        const float brX = baseCx + px * halfW;
        const float brY = baseCy + py * halfW;

        const float* col = e.visible ? g_oofVisibleColor : g_oofOccludedColor;
        dl->AddTriangleFilled(
            ImVec2(tipX, tipY), ImVec2(blX, blY), ImVec2(brX, brY), ToU32(col));
    }

    static void DrawBoneDebug(ImDrawList* dl, const CombatShared::Enemy& e) {
        const ImU32 dotCol = IM_COL32(255, 255, 0, 255);
        const ImU32 textCol = IM_COL32(255, 255, 255, 255);
        const ImU32 textOut = IM_COL32(0, 0, 0, 255);

        for (int i = 0; i < 32; i++) {
            if (e.bones[i].Length() < 1.0f) continue;
            Vec3 s;
            if (!CombatShared::WorldToScreen(e.bones[i], s)) continue;

            dl->AddCircleFilled(ImVec2(s.x, s.y), 4.0f, dotCol);
            dl->AddCircle(ImVec2(s.x, s.y), 4.0f, IM_COL32(0, 0, 0, 255), 0, 1.5f);

            char buf[8];
            snprintf(buf, sizeof(buf), "%d", i);
            const ImVec2 ts = ImGui::CalcTextSize(buf);
            const float tx = s.x + 6.0f;
            const float ty = s.y - ts.y * 0.5f;

            dl->AddText(ImVec2(tx + 1.0f, ty + 1.0f), textOut, buf);
            dl->AddText(ImVec2(tx - 1.0f, ty + 1.0f), textOut, buf);
            dl->AddText(ImVec2(tx + 1.0f, ty - 1.0f), textOut, buf);
            dl->AddText(ImVec2(tx - 1.0f, ty - 1.0f), textOut, buf);
            dl->AddText(ImVec2(tx, ty), textCol, buf);
        }
    }

    static void DrawSkeleton(ImDrawList* dl, const CombatShared::Enemy& e) {
        if (g_skeletonEnabled == 0) return;

        // CS2 bone ids (see cstypes::bone_ids): spine_4 = 23, legs = 17..22.
        static const int kPairs[][2] = {
            { 7, 6 },   // head -> neck
            { 6, 23 },  // neck -> spine_4
            { 23, 4 },  // spine_4 -> spine_3
            { 4, 3 },   // spine_3 -> spine_2
            { 3, 2 },   // spine_2 -> spine_1
            { 2, 1 },   // spine_1 -> pelvis
            { 23, 8 },  // spine_4 -> left clavicle
            { 8, 9 },   // left clavicle -> upper arm
            { 9, 10 },  // left upper -> lower arm
            { 10, 11 }, // left lower arm -> hand
            { 23, 12 }, // spine_4 -> right clavicle
            { 12, 13 }, // right clavicle -> upper arm
            { 13, 14 }, // right upper -> lower arm
            { 14, 15 }, // right lower arm -> hand
            { 1, 17 },  // pelvis -> left thigh
            { 17, 18 }, // left thigh -> calf
            { 18, 19 }, // left calf -> foot
            { 1, 20 },  // pelvis -> right thigh
            { 20, 21 }, // right thigh -> calf
            { 21, 22 }, // right calf -> foot
        };

        const float* skelCol = e.visible ? g_skeletonColor : g_skeletonOccludedColor;
        const ImU32 color = ToU32(skelCol);
        const ImU32 outline = IM_COL32(0, 0, 0, 200);
        constexpr int kPairCount = (int)(sizeof(kPairs) / sizeof(kPairs[0]));
        const float thick = g_skeletonThickness;

        for (int i = 0; i < kPairCount; i++) {
            const int a = kPairs[i][0];
            const int b = kPairs[i][1];
            if (e.bones[a].Length() < 1.0f) continue;
            if (e.bones[b].Length() < 1.0f) continue;

            const float da = (e.bones[a] - e.origin).Length();
            const float db = (e.bones[b] - e.origin).Length();
            if (da > 150.0f || db > 150.0f) continue;

            Vec3 sa, sb;
            if (!CombatShared::WorldToScreen(e.bones[a], sa)) continue;
            if (!CombatShared::WorldToScreen(e.bones[b], sb)) continue;

            dl->AddLine(ImVec2(sa.x, sa.y), ImVec2(sb.x, sb.y), outline, thick + 1.5f);
            dl->AddLine(ImVec2(sa.x, sa.y), ImVec2(sb.x, sb.y), color, thick);
        }
    }

    static void DrawFovCircle(ImDrawList* dl) {
        if (g_fovCircleEnabled == 0) return;

        const float fovDeg = Legit::GetActiveFov();
        if (fovDeg < 0.1f || fovDeg > 90.0f) return;

        ImGuiIO& io = ImGui::GetIO();
        const float cx = io.DisplaySize.x * 0.5f;
        const float cy = io.DisplaySize.y * 0.5f;

        const float fovRad = fovDeg * 3.14159265f / 180.0f;

        constexpr float kHalfVfovTan = 0.62f;
        const float radius = (io.DisplaySize.y * 0.5f) * tanf(fovRad) / kHalfVfovTan;

        if (radius < 1.0f || radius > 4000.0f) return;

        dl->AddCircle(ImVec2(cx, cy), radius, ToU32(g_fovCircleColor), 0, 1.5f);
    }

    static void DrawItemOverlay(ImDrawList* dl) {
        if (g_itemOverlayEnabled == 0) return;
        if (g_itemOverlayText == 0 && g_itemOverlayDistance == 0) return;
        if (!CombatShared::GetLocalPawn()) return;

        const auto items = CombatShared::GetWorldItemsCached();
        if (items.empty()) return;

        const ImU32 color = ToU32(g_itemOverlayColor);

        for (const auto& item : items) {
            if (g_itemOverlayMaxDistance > 0.0f && item.distance > g_itemOverlayMaxDistance) continue;

            Vec3 screen;
            if (!CombatShared::WorldToScreen(item.origin, screen)) continue;

            const bool showText = g_itemOverlayText != 0 && item.name[0] != '\0';
            const bool showDistance = g_itemOverlayDistance != 0;

            char label[128];
            if (showText && showDistance) {
                snprintf(label, sizeof(label), "%s [%.0fm]", item.name, item.distance);
            }
            else if (showText) {
                snprintf(label, sizeof(label), "%s", item.name);
            }
            else {
                snprintf(label, sizeof(label), "[%.0fm]", item.distance);
            }

            const ImVec2 size = ImGui::CalcTextSize(label);
            DrawOutlinedText(dl, screen.x - size.x * 0.5f, screen.y, label, color);
        }
    }

    static void ClampSpectatorPosition(float& x, float& y, float width, float height) {
        const ImVec2 display = ImGui::GetIO().DisplaySize;
        if (x < 0.0f) x = 0.0f;
        if (y < 0.0f) y = 0.0f;
        if (x > display.x - width) x = display.x - width;
        if (y > display.y - height) y = display.y - height;
        if (x < 0.0f) x = 0.0f;
        if (y < 0.0f) y = 0.0f;
    }

    static bool PointerOverMenu(const ImVec2& pos) {
        ImGuiWindow* menu = ImGui::FindWindowByName("##lavender_root");
        if (!menu || !menu->WasActive) return false;
        return pos.x >= menu->Pos.x && pos.x <= menu->Pos.x + menu->Size.x
            && pos.y >= menu->Pos.y && pos.y <= menu->Pos.y + menu->Size.y;
    }

    static void UpdateSpectatorDrag(float x, float y, float width, float height) {
        const ImGuiIO& io = ImGui::GetIO();
        const ImVec2 mouse = io.MousePos;

        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) g_spectatorDragging = false;

        const bool hovered = mouse.x >= x && mouse.x <= x + width
            && mouse.y >= y && mouse.y <= y + height;

        const bool popupOpen = ImGui::IsPopupOpen(nullptr,
            ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);

        if (!g_spectatorDragging && hovered && !popupOpen && !PointerOverMenu(mouse)
            && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            g_spectatorDragging = true;
            g_spectatorDragOffset = ImVec2(mouse.x - x, mouse.y - y);
        }

        if (!g_spectatorDragging) return;

        float nx = mouse.x - g_spectatorDragOffset.x;
        float ny = mouse.y - g_spectatorDragOffset.y;
        ClampSpectatorPosition(nx, ny, width, height);

        g_spectatorListPos[0] = nx;
        g_spectatorListPos[1] = ny;
    }

    static void DrawSpectatorList(ImDrawList* dl) {
        if (g_spectatorListEnabled == 0) return;
        if (!CombatShared::GetLocalPawn()) return;

        const auto spectators = CombatShared::GetSpectatorsCached();
        if (spectators.empty()) return;

        const ImGuiIO& io = ImGui::GetIO();
        const float margin = 12.0f;
        const float pad = 8.0f;
        const float rowH = ImGui::GetTextLineHeight() + 6.0f;

        float maxWidth = ImGui::CalcTextSize("Spectators").x;
        for (const auto& s : spectators) {
            const float w = ImGui::CalcTextSize(s.c_str()).x;
            if (w > maxWidth) maxWidth = w;
        }

        const float boxW = maxWidth + pad * 2.0f;
        const float boxH = rowH * (float)(spectators.size() + 1);

        const bool hasPosition = g_spectatorListPos[0] >= 0.0f && g_spectatorListPos[1] >= 0.0f;
        float x = hasPosition ? g_spectatorListPos[0] : io.DisplaySize.x - boxW - margin;
        float y = hasPosition ? g_spectatorListPos[1] : io.DisplaySize.y * 0.5f - boxH * 0.5f;

        if (Renderer::IsMenuOpen()) {
            UpdateSpectatorDrag(x, y, boxW, boxH);

            if (g_spectatorListPos[0] >= 0.0f && g_spectatorListPos[1] >= 0.0f) {
                x = g_spectatorListPos[0];
                y = g_spectatorListPos[1];
            }
        }

        ClampSpectatorPosition(x, y, boxW, boxH);

        dl->AddRectFilled(ImVec2(x, y), ImVec2(x + boxW, y + boxH), IM_COL32(12, 12, 14, 200), 4.0f);
        dl->AddRect(ImVec2(x, y), ImVec2(x + boxW, y + boxH), IM_COL32(0, 0, 0, 200), 4.0f);

        const ImU32 headerColor = ImGui::ColorConvertFloat4ToU32(
            ImVec4(g_spectatorListColor[0], g_spectatorListColor[1], g_spectatorListColor[2], 1.0f));
        dl->AddText(ImVec2(x + pad, y + 3.0f), headerColor, "Spectators");

        float ty = y + rowH;
        for (const auto& s : spectators) {
            dl->AddText(ImVec2(x + pad, ty + 3.0f), IM_COL32(235, 235, 235, 255), s.c_str());
            ty += rowH;
        }
    }

    void Render() {
        ImDrawList* dl = ImGui::GetBackgroundDrawList();
        if (!dl) return;

        DrawItemOverlay(dl);
        DrawSpectatorList(dl);
        DrawFovCircle(dl);

        if (g_enabled == 0) return;

        uintptr_t localPawn = CombatShared::GetLocalPawn();
        if (!localPawn) return;

        const int localTeam = ReadTeam(localPawn);

        const auto& enemies = CombatShared::EnemiesFrame();

        Vec3 localEye;
        const bool haveEye = CombatShared::GetEyePosition(localPawn, localEye);

        Vec3 viewAngles;
        const bool haveViewAngles = ReadViewAngles(viewAngles);

        for (const auto& e : enemies) {
            if (g_teamCheck != 0 && e.team == localTeam) continue;

            bool visible = false;
            if (haveEye && e.headPos.Length() > 1.0f) {
                visible = CombatShared::IsVisible(localEye, e.headPos, localPawn, e.pawn);
            }

            CombatShared::Enemy shaded = e;
            shaded.visible = visible;

            if (haveEye && haveViewAngles) {
                DrawOofArrow(dl, shaded, localEye, viewAngles);
            }

            Bounds b;
            if (!ComputeBounds(e.pawn, e.origin, b)) continue;

            if (g_skeletonDebug != 0) {
                DrawBoneDebug(dl, shaded);
            }

            DrawSkeleton(dl, shaded);

            SideOffsets off{ 0.0f, 0.0f, 0.0f, 0.0f };

            if (g_boxEnabled != 0) DrawBox(dl, b, shaded);
            DrawHealthBar(dl, b, shaded, off);
            DrawAmmoBar(dl, b, shaded, off);
            DrawName(dl, b, shaded, off);
            DrawWeapon(dl, b, shaded, off);
            DrawFlags(dl, b, shaded);
        }
    }

    void Shutdown() {}

    bool IsEnabled() { return g_enabled != 0; }
    void SetEnabled(bool enabled) { InterlockedExchange(&g_enabled, enabled ? 1 : 0); }

    bool IsTeamCheck() { return g_teamCheck != 0; }
    void SetTeamCheck(bool enabled) { InterlockedExchange(&g_teamCheck, enabled ? 1 : 0); }

    bool IsBoxEnabled() { return g_boxEnabled != 0; }
    void SetBoxEnabled(bool enabled) { InterlockedExchange(&g_boxEnabled, enabled ? 1 : 0); }

    int GetBoxStyle() { return g_boxStyle; }
    void SetBoxStyle(int style) {
        if (style < 0) style = 0;
        if (style > 1) style = 1;
        InterlockedExchange(&g_boxStyle, style);
    }

    bool IsBoxFillEnabled() { return g_boxFill != 0; }
    void SetBoxFillEnabled(bool enabled) { InterlockedExchange(&g_boxFill, enabled ? 1 : 0); }

    bool IsBoxOutlineEnabled() { return g_boxOutline != 0; }
    void SetBoxOutlineEnabled(bool enabled) { InterlockedExchange(&g_boxOutline, enabled ? 1 : 0); }

    float GetBoxCornerLength() { return (float)g_boxCornerLength; }
    void SetBoxCornerLength(float length) {
        if (length < 1.0f) length = 1.0f;
        if (length > 30.0f) length = 30.0f;
        InterlockedExchange(&g_boxCornerLength, (LONG)length);
    }

    float* GetBoxVisibleColor() { return g_boxVisibleColor; }
    float* GetBoxOccludedColor() { return g_boxOccludedColor; }
    float* GetBoxFillColor() { return g_boxFillColor; }

    void SetBoxVisibleColor(const float color[4]) {
        g_boxVisibleColor[0] = color[0];
        g_boxVisibleColor[1] = color[1];
        g_boxVisibleColor[2] = color[2];
        g_boxVisibleColor[3] = color[3];
    }

    void SetBoxOccludedColor(const float color[4]) {
        g_boxOccludedColor[0] = color[0];
        g_boxOccludedColor[1] = color[1];
        g_boxOccludedColor[2] = color[2];
        g_boxOccludedColor[3] = color[3];
    }

    void SetBoxFillColor(const float color[4]) {
        g_boxFillColor[0] = color[0];
        g_boxFillColor[1] = color[1];
        g_boxFillColor[2] = color[2];
        g_boxFillColor[3] = color[3];
    }

    bool IsHealthEnabled() { return g_healthEnabled != 0; }
    void SetHealthEnabled(bool enabled) { InterlockedExchange(&g_healthEnabled, enabled ? 1 : 0); }

    int GetHealthPosition() { return g_healthPosition; }
    void SetHealthPosition(int position) {
        if (position < 0) position = 0;
        if (position > 2) position = 2;
        InterlockedExchange(&g_healthPosition, position);
    }

    int GetHealthStyle() { return g_healthStyle; }
    void SetHealthStyle(int style) {
        if (style < 0) style = 0;
        if (style > 1) style = 1;
        InterlockedExchange(&g_healthStyle, style);
    }

    float* GetHealthColor() { return g_healthColor; }
    float* GetHealthLowColor() { return g_healthLowColor; }
    float* GetHealthHighColor() { return g_healthHighColor; }

    void SetHealthColor(const float color[4]) {
        g_healthColor[0] = color[0];
        g_healthColor[1] = color[1];
        g_healthColor[2] = color[2];
        g_healthColor[3] = color[3];
    }

    void SetHealthLowColor(const float color[4]) {
        g_healthLowColor[0] = color[0];
        g_healthLowColor[1] = color[1];
        g_healthLowColor[2] = color[2];
        g_healthLowColor[3] = color[3];
    }

    void SetHealthHighColor(const float color[4]) {
        g_healthHighColor[0] = color[0];
        g_healthHighColor[1] = color[1];
        g_healthHighColor[2] = color[2];
        g_healthHighColor[3] = color[3];
    }

    bool IsHealthShowValue() { return g_healthShowValue != 0; }
    void SetHealthShowValue(bool enabled) { InterlockedExchange(&g_healthShowValue, enabled ? 1 : 0); }

    float GetHealthThickness() { return (float)g_healthThickness; }
    void SetHealthThickness(float thickness) {
        if (thickness < 1.0f) thickness = 1.0f;
        if (thickness > 6.0f) thickness = 6.0f;
        InterlockedExchange(&g_healthThickness, (LONG)thickness);
    }

    bool IsAmmoEnabled() { return g_ammoEnabled != 0; }
    void SetAmmoEnabled(bool enabled) { InterlockedExchange(&g_ammoEnabled, enabled ? 1 : 0); }

    int GetAmmoPosition() { return g_ammoPosition; }
    void SetAmmoPosition(int position) {
        if (position < 0) position = 0;
        if (position > 2) position = 2;
        InterlockedExchange(&g_ammoPosition, position);
    }

    float* GetAmmoColor() { return g_ammoColor; }
    void SetAmmoColor(const float color[4]) {
        g_ammoColor[0] = color[0];
        g_ammoColor[1] = color[1];
        g_ammoColor[2] = color[2];
        g_ammoColor[3] = color[3];
    }

    bool IsAmmoShowValue() { return g_ammoShowValue != 0; }
    void SetAmmoShowValue(bool enabled) { InterlockedExchange(&g_ammoShowValue, enabled ? 1 : 0); }

    float GetAmmoThickness() { return (float)g_ammoThickness; }
    void SetAmmoThickness(float thickness) {
        if (thickness < 1.0f) thickness = 1.0f;
        if (thickness > 6.0f) thickness = 6.0f;
        InterlockedExchange(&g_ammoThickness, (LONG)thickness);
    }

    bool IsNameEnabled() { return g_nameEnabled != 0; }
    void SetNameEnabled(bool enabled) { InterlockedExchange(&g_nameEnabled, enabled ? 1 : 0); }

    int GetNamePosition() { return g_namePosition; }
    void SetNamePosition(int position) {
        if (position < 0) position = 0;
        if (position > 1) position = 1;
        InterlockedExchange(&g_namePosition, position);
    }

    float* GetNameColor() { return g_nameColor; }
    float* GetNameOccludedColor() { return g_nameOccludedColor; }

    void SetNameColor(const float color[4]) {
        g_nameColor[0] = color[0];
        g_nameColor[1] = color[1];
        g_nameColor[2] = color[2];
        g_nameColor[3] = color[3];
    }

    void SetNameOccludedColor(const float color[4]) {
        g_nameOccludedColor[0] = color[0];
        g_nameOccludedColor[1] = color[1];
        g_nameOccludedColor[2] = color[2];
        g_nameOccludedColor[3] = color[3];
    }

    bool IsSkeletonEnabled() { return g_skeletonEnabled != 0; }
    void SetSkeletonEnabled(bool enabled) { InterlockedExchange(&g_skeletonEnabled, enabled ? 1 : 0); }

    float* GetSkeletonColor() { return g_skeletonColor; }
    float* GetSkeletonOccludedColor() { return g_skeletonOccludedColor; }

    void SetSkeletonColor(const float color[4]) {
        g_skeletonColor[0] = color[0];
        g_skeletonColor[1] = color[1];
        g_skeletonColor[2] = color[2];
        g_skeletonColor[3] = color[3];
    }

    void SetSkeletonOccludedColor(const float color[4]) {
        g_skeletonOccludedColor[0] = color[0];
        g_skeletonOccludedColor[1] = color[1];
        g_skeletonOccludedColor[2] = color[2];
        g_skeletonOccludedColor[3] = color[3];
    }

    float GetSkeletonThickness() { return g_skeletonThickness; }
    void SetSkeletonThickness(float thickness) {
        if (thickness < 0.5f) thickness = 0.5f;
        if (thickness > 5.0f) thickness = 5.0f;
        g_skeletonThickness = thickness;
    }

    bool IsSkeletonDebug() { return g_skeletonDebug != 0; }
    void SetSkeletonDebug(bool enabled) { InterlockedExchange(&g_skeletonDebug, enabled ? 1 : 0); }

    bool IsFovCircleEnabled() { return g_fovCircleEnabled != 0; }
    void SetFovCircleEnabled(bool enabled) { InterlockedExchange(&g_fovCircleEnabled, enabled ? 1 : 0); }

    float* GetFovCircleColor() { return g_fovCircleColor; }
    void SetFovCircleColor(const float color[4]) {
        g_fovCircleColor[0] = color[0];
        g_fovCircleColor[1] = color[1];
        g_fovCircleColor[2] = color[2];
        g_fovCircleColor[3] = color[3];
    }

    bool IsWeaponEnabled() { return g_weaponEnabled != 0; }
    void SetWeaponEnabled(bool enabled) { InterlockedExchange(&g_weaponEnabled, enabled ? 1 : 0); }

    int GetWeaponIconMode() { return (int)g_weaponIconMode; }
    void SetWeaponIconMode(int mode) {
        if (mode < 0) mode = 0;
        if (mode > 2) mode = 2;
        InterlockedExchange(&g_weaponIconMode, mode);
    }

    float* GetWeaponColor() { return g_weaponColor; }
    float* GetWeaponOccludedColor() { return g_weaponOccludedColor; }

    void SetWeaponColor(const float color[4]) {
        g_weaponColor[0] = color[0];
        g_weaponColor[1] = color[1];
        g_weaponColor[2] = color[2];
        g_weaponColor[3] = color[3];
    }

    void SetWeaponOccludedColor(const float color[4]) {
        g_weaponOccludedColor[0] = color[0];
        g_weaponOccludedColor[1] = color[1];
        g_weaponOccludedColor[2] = color[2];
        g_weaponOccludedColor[3] = color[3];
    }

    bool IsFlagsEnabled() { return g_flagsEnabled != 0; }
    void SetFlagsEnabled(bool enabled) { InterlockedExchange(&g_flagsEnabled, enabled ? 1 : 0); }

    uint32_t GetFlags() { return (uint32_t)g_flags; }

    void SetFlags(uint32_t flags) {
        InterlockedExchange(&g_flags, (LONG)(flags & ((1u << FlagCount) - 1u)));
    }

    bool GetFlag(int index) {
        if (index < 0 || index >= FlagCount) return false;
        return (g_flags & (1 << index)) != 0;
    }

    void SetFlag(int index, bool enabled) {
        if (index < 0 || index >= FlagCount) return;
        LONG current = InterlockedCompareExchange(&g_flags, 0, 0);
        LONG updated;
        do {
            updated = enabled ? (current | (1 << index)) : (current & ~(1 << index));
            LONG previous = InterlockedCompareExchange(&g_flags, updated, current);
            if (previous == current) break;
            current = previous;
        } while (true);
    }

    bool IsOofEnabled() { return g_oofEnabled != 0; }
    void SetOofEnabled(bool enabled) { InterlockedExchange(&g_oofEnabled, enabled ? 1 : 0); }

    float GetOofRadiusX() { return g_oofRadiusX; }
    void SetOofRadiusX(float radius) {
        if (radius < 50.0f) radius = 50.0f;
        if (radius > 1000.0f) radius = 1000.0f;
        g_oofRadiusX = radius;
    }

    float GetOofRadiusY() { return g_oofRadiusY; }
    void SetOofRadiusY(float radius) {
        if (radius < 50.0f) radius = 50.0f;
        if (radius > 1000.0f) radius = 1000.0f;
        g_oofRadiusY = radius;
    }

    float GetOofWidth() { return g_oofWidth; }
    void SetOofWidth(float width) {
        if (width < 4.0f) width = 4.0f;
        if (width > 80.0f) width = 80.0f;
        g_oofWidth = width;
    }

    float GetOofHeight() { return g_oofHeight; }
    void SetOofHeight(float height) {
        if (height < 4.0f) height = 4.0f;
        if (height > 80.0f) height = 80.0f;
        g_oofHeight = height;
    }

    float* GetOofVisibleColor() { return g_oofVisibleColor; }
    float* GetOofOccludedColor() { return g_oofOccludedColor; }

    void SetOofVisibleColor(const float color[4]) {
        g_oofVisibleColor[0] = color[0];
        g_oofVisibleColor[1] = color[1];
        g_oofVisibleColor[2] = color[2];
        g_oofVisibleColor[3] = color[3];
    }

    void SetOofOccludedColor(const float color[4]) {
        g_oofOccludedColor[0] = color[0];
        g_oofOccludedColor[1] = color[1];
        g_oofOccludedColor[2] = color[2];
        g_oofOccludedColor[3] = color[3];
    }

    bool IsItemOverlayEnabled() { return g_itemOverlayEnabled != 0; }
    void SetItemOverlayEnabled(bool enabled) { InterlockedExchange(&g_itemOverlayEnabled, enabled ? 1 : 0); }

    bool IsItemOverlayText() { return g_itemOverlayText != 0; }
    void SetItemOverlayText(bool enabled) { InterlockedExchange(&g_itemOverlayText, enabled ? 1 : 0); }

    bool IsItemOverlayDistance() { return g_itemOverlayDistance != 0; }
    void SetItemOverlayDistance(bool enabled) { InterlockedExchange(&g_itemOverlayDistance, enabled ? 1 : 0); }

    float GetItemOverlayMaxDistance() { return g_itemOverlayMaxDistance; }
    void SetItemOverlayMaxDistance(float distance) {
        if (distance < 0.0f) distance = 0.0f;
        if (distance > 200.0f) distance = 200.0f;
        g_itemOverlayMaxDistance = distance;
    }

    float* GetItemOverlayColor() { return g_itemOverlayColor; }
    void SetItemOverlayColor(const float color[4]) {
        g_itemOverlayColor[0] = color[0];
        g_itemOverlayColor[1] = color[1];
        g_itemOverlayColor[2] = color[2];
        g_itemOverlayColor[3] = color[3];
    }

    bool IsSpectatorListEnabled() { return g_spectatorListEnabled != 0; }
    void SetSpectatorListEnabled(bool enabled) { InterlockedExchange(&g_spectatorListEnabled, enabled ? 1 : 0); }

    float* GetSpectatorListColor() { return g_spectatorListColor; }
    void SetSpectatorListColor(const float color[4]) {
        g_spectatorListColor[0] = color[0];
        g_spectatorListColor[1] = color[1];
        g_spectatorListColor[2] = color[2];
        g_spectatorListColor[3] = color[3];
    }

    float* GetSpectatorListPosition() { return g_spectatorListPos; }
    void SetSpectatorListPosition(const float position[2]) {
        g_spectatorListPos[0] = position[0];
        g_spectatorListPos[1] = position[1];
    }
}