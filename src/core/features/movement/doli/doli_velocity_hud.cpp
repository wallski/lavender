#include "pch.h"
#include "doli_velocity_hud.h"
#include "render/Renderer.h"
#include "render/Style.h"
#include "imgui_internal.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <mutex>

namespace Doli {
namespace {
    struct Sample { float speed = 0.f, vz = 0.f; bool ground = false; };
    static std::mutex g_mtx;
    static VelocityHudSettings g_s;
    static Sample g_last{};
    static bool g_have = false;
    static bool g_dragging = false;
    static ImVec2 g_dragOffset(0.0f, 0.0f);

    static bool PointerOverMenu(const ImVec2& pos) {
        ImGuiWindow* menu = ImGui::FindWindowByName("##lavender_root");
        if (!menu || !menu->WasActive) return false;
        return pos.x >= menu->Pos.x && pos.x <= menu->Pos.x + menu->Size.x
            && pos.y >= menu->Pos.y && pos.y <= menu->Pos.y + menu->Size.y;
    }

    static void ClampVelocityPos(float& x, float& y, float w, float h) {
        const ImVec2 d = ImGui::GetIO().DisplaySize;
        if (x < 0.0f) x = 0.0f;
        if (y < 0.0f) y = 0.0f;
        if (x > d.x - w) x = d.x - w;
        if (y > d.y - h) y = d.y - h;
        if (x < 0.0f) x = 0.0f;
        if (y < 0.0f) y = 0.0f;
    }

    static void UpdateVelocityDrag(float x, float y, float width, float height) {
        const ImGuiIO& io = ImGui::GetIO();
        const ImVec2 mouse = io.MousePos;

        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) g_dragging = false;

        const bool hovered = mouse.x >= x && mouse.x <= x + width
            && mouse.y >= y && mouse.y <= y + height;

        const bool popupOpen = ImGui::IsPopupOpen(nullptr,
            ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);

        if (!g_dragging && hovered && !popupOpen && !PointerOverMenu(mouse)
            && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            g_dragging = true;
            g_dragOffset = ImVec2(mouse.x - x, mouse.y - y);
        }

        if (!g_dragging) return;

        float nx = mouse.x - g_dragOffset.x;
        float ny = mouse.y - g_dragOffset.y;
        ClampVelocityPos(nx, ny, width, height);
        g_s.x = nx;
        g_s.y = ny;
    }
}

    VelocityHudSettings& velocityHudSettings() { return g_s; }

    void velocityHudPush(float speed, float vz, bool ground) {
        std::lock_guard<std::mutex> l(g_mtx);
        g_last = {speed, vz, ground};
        g_have = true;
    }
    void velocityHudClear() {
        std::lock_guard<std::mutex> l(g_mtx);
        g_have = false;
        g_last = {};
    }

    void velocityHudRender() {
        if (!g_s.enabled || !ImGui::GetDrawListSharedData()) return;
        ImDrawList* dl = ImGui::GetBackgroundDrawList();
        if (!dl) return;

        Sample s;
        {
            std::lock_guard<std::mutex> l(g_mtx);
            if (!g_have) return;
            s = g_last;
        }

        ImFont* font = ImGui::GetFont();
        if (!font) return;

        const ImVec2 screen = ImGui::GetIO().DisplaySize;
        const float mainSize = (float)std::clamp(g_s.size, 10, 48);
        const float labelSize = std::max(9.0f, mainSize * 0.38f);
        const float unitSize = std::max(9.0f, mainSize * 0.42f);
        const float vzSize = std::max(10.0f, mainSize * 0.50f);
        const float barH = std::max(2.0f, mainSize * 0.10f);

        char speedTxt[24];
        snprintf(speedTxt, sizeof(speedTxt), "%d", (int)(s.speed + 0.5f));
        char vzTxt[32];
        snprintf(vzTxt, sizeof(vzTxt), "vz %+d", (int)std::lround(s.vz));

        const ImVec2 labelDim = font->CalcTextSizeA(labelSize, FLT_MAX, 0.0f, "VELOCITY");
        const ImVec2 numDim = font->CalcTextSizeA(mainSize, FLT_MAX, 0.0f, speedTxt);
        const ImVec2 unitDim = font->CalcTextSizeA(unitSize, FLT_MAX, 0.0f, "u/s");
        const ImVec2 vzDim = font->CalcTextSizeA(vzSize, FLT_MAX, 0.0f, vzTxt);

        const float padX = mainSize * 0.55f;
        const float padY = mainSize * 0.42f;
        const float gap = mainSize * 0.16f;
        const float contentW = std::max(labelDim.x, numDim.x + gap + unitDim.x);
        const float boxW = padX * 2.0f + contentW;
        float boxH = padY * 2.0f + labelDim.y + 2.0f + numDim.y;
        if (g_s.showVz) boxH += 2.0f + vzDim.y;
        boxH += 4.0f + barH;

        float px = g_s.x < 0.0f ? std::floor(screen.x * 0.5f - boxW * 0.5f) : g_s.x;
        float py = g_s.y < 0.0f ? std::floor(screen.y * 0.60f) : g_s.y;

        if (Renderer::IsMenuOpen()) UpdateVelocityDrag(px, py, boxW, boxH);

        if (g_s.x >= 0.0f && g_s.y >= 0.0f) {
            px = g_s.x;
            py = g_s.y;
            ClampVelocityPos(px, py, boxW, boxH);
            g_s.x = px;
            g_s.y = py;
        }

        const ImVec2 p0(px, py), p1(px + boxW, py + boxH);
        const float round = 8.0f;

        const float bgAlpha = g_s.opaque ? 0.96f : std::clamp(g_s.alpha, 0.0f, 1.0f);
        dl->AddRectFilled(p0, p1, ImGui::GetColorU32(ImVec4(0.045f, 0.045f, 0.055f, bgAlpha)), round);
        dl->AddRect(p0, p1, ImGui::GetColorU32(ImVec4(1.0f, 1.0f, 1.0f, 0.10f)), round, 0, 1.0f);
        dl->AddRectFilled(ImVec2(px + 3.0f, py + 8.0f), ImVec2(px + 5.0f, py + boxH - 8.0f),
            ImGui::GetColorU32(ImVec4(Style::Accent.x, Style::Accent.y, Style::Accent.z, 0.85f)), 1.0f);

        const ImU32 labelCol = ImGui::GetColorU32(ImVec4(1.0f, 1.0f, 1.0f, 0.45f));
        const ImU32 unitCol = ImGui::GetColorU32(ImVec4(1.0f, 1.0f, 1.0f, 0.45f));
        const ImU32 vzCol = ImGui::GetColorU32(ImVec4(1.0f, 1.0f, 1.0f, 0.62f));
        const ImU32 speedCol = s.ground
            ? ImGui::GetColorU32(ImVec4(1.0f, 1.0f, 1.0f, 0.96f))
            : ImGui::GetColorU32(ImVec4(0.52f, 0.66f, 1.0f, 0.98f));

        const float tx = px + padX;
        float ty = py + padY;

        dl->AddText(font, labelSize, ImVec2(tx, ty), labelCol, "VELOCITY");
        ty += labelDim.y + 2.0f;

        dl->AddText(font, mainSize, ImVec2(tx, ty), speedCol, speedTxt);
        dl->AddText(font, unitSize, ImVec2(tx + numDim.x + gap, ty + numDim.y - unitDim.y), unitCol, "u/s");
        ty += numDim.y;

        if (g_s.showVz) {
            ty += 2.0f;
            dl->AddText(font, vzSize, ImVec2(tx, ty), vzCol, vzTxt);
            ty += vzDim.y;
        }

        ty += 4.0f;
        const float barW = contentW;
        dl->AddRectFilled(ImVec2(tx, ty), ImVec2(tx + barW, ty + barH),
            ImGui::GetColorU32(ImVec4(1.0f, 1.0f, 1.0f, 0.12f)), barH * 0.5f);
        const float frac = std::clamp(s.speed / 350.0f, 0.0f, 1.0f);
        if (frac > 0.0f) {
            dl->AddRectFilled(ImVec2(tx, ty), ImVec2(tx + barW * frac, ty + barH),
                speedCol, barH * 0.5f);
        }
    }
}
