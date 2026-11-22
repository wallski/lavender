#include "pch.h"
#include "doli_velocity_hud.h"
#include "render/Renderer.h"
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

        const ImVec2 screen = ImGui::GetIO().DisplaySize;
        const float fs = (float)std::clamp(g_s.size, 10, 48);
        char speedTxt[24], vzTxt[32];
        snprintf(speedTxt, sizeof(speedTxt), "%d", (int)(s.speed + 0.5f));
        snprintf(vzTxt, sizeof(vzTxt), "vz %d", (int)(s.vz + 0.5f));
        const float wLabel = ImGui::CalcTextSize("VEL").x;
        const float wSpeed = ImGui::CalcTextSize(speedTxt).x;
        const float wVz = g_s.showVz ? ImGui::CalcTextSize(vzTxt).x : 0.f;
        const float pad = 8.f;
        const float boxW = wLabel + 6.f + wSpeed + (g_s.showVz ? 10.f + wVz : 0.f) + pad * 2.f;
        const float boxH = fs + pad * 2.f;

        float px = g_s.x < 0.f ? std::floor(screen.x * 0.5f - boxW * 0.5f) : g_s.x;
        float py = g_s.y < 0.f ? std::floor(screen.y * 0.58f) : g_s.y;

        if (Renderer::IsMenuOpen()) UpdateVelocityDrag(px, py, boxW, boxH);

        if (g_s.x >= 0.f && g_s.y >= 0.f) {
            px = g_s.x;
            py = g_s.y;
            ClampVelocityPos(px, py, boxW, boxH);
            g_s.x = px;
            g_s.y = py;
        }

        const ImVec2 p0(px, py), p1(px + boxW, py + boxH);

        if (!g_s.opaque)
            dl->AddRectFilled(p0, p1, IM_COL32(8, 8, 8, (int)(255.f * std::clamp(g_s.alpha, 0.f, 1.f))), 4.f);
        else
            dl->AddRectFilled(p0, p1, IM_COL32(8, 8, 8, 255), 4.f);
        dl->AddRect(p0, p1, IM_COL32(150, 100, 220, 255), 4.f, 0, 1.f);

        const float ty = py + (boxH - fs) * 0.5f;
        const ImU32 dim = IM_COL32(140, 140, 150, 255);
        const ImU32 bright = s.ground ? IM_COL32(220, 220, 230, 255) : IM_COL32(185, 130, 255, 255);
        ImFont* font = ImGui::GetFont();
        float cx = px + pad;
        dl->AddText(font, fs * 0.7f, ImVec2(cx, ty + fs * 0.15f), dim, "VEL");
        cx += wLabel + 6.f;
        dl->AddText(font, fs, ImVec2(cx, ty), bright, speedTxt);
        if (g_s.showVz) {
            cx += wSpeed + 10.f;
            dl->AddText(font, fs * 0.65f, ImVec2(cx, ty + fs * 0.2f), dim, vzTxt);
        }
    }
}
