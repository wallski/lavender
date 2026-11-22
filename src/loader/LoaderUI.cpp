#include "pch.h"
#include "loader/LoaderUI.h"
#include "loader/LoaderApp.h"
#include "loader/Backdrop.h"
#include "loader/Auth.h"
#include "render/Style.h"
#include "imgui.h"
#include "imgui_internal.h"

namespace LoaderUI {

    static const char* g_state = "Ready";
    static const char* g_hint = "Ready to inject";
    static bool g_debugConsole = false;

    static bool  g_dragging = false;
    static POINT g_grabOffset = { 0, 0 };
    static float g_consoleAnim = 0.0f;

    static constexpr float kTitleH = 44.0f;
    static constexpr float kMarginX = 24.0f;
    static constexpr float kRadius = 12.0f;

    static void TextLeft(ImDrawList* d, ImFont* f, float size, ImVec2 pos, ImU32 col, const char* txt) {
        d->AddText(f, size, pos, col, txt);
    }

    static void TextRight(ImDrawList* d, ImFont* f, float size, float rightX, float y, ImU32 col, const char* txt) {
        const ImVec2 dim = f->CalcTextSizeA(size, FLT_MAX, 0.0f, txt);
        d->AddText(f, size, ImVec2(rightX - dim.x, y), col, txt);
    }

    static bool TrafficDot(const char* id, ImVec2 center, ImVec4 color, int glyph, bool groupHovered) {
        const float hit = 22.0f;
        ImGui::SetCursorScreenPos(ImVec2(center.x - hit * 0.5f, center.y - hit * 0.5f));
        ImGui::InvisibleButton(id, ImVec2(hit, hit));
        const bool hovered = ImGui::IsItemHovered();
        const bool clicked = ImGui::IsItemClicked();

        ImDrawList* d = ImGui::GetWindowDrawList();
        const float r = 6.0f;

        ImVec4 c = color;
        if (hovered) { c.x *= 0.92f; c.y *= 0.92f; c.z *= 0.92f; }

        d->AddCircleFilled(center, r, ImGui::GetColorU32(c), 32);
        d->AddCircle(center, r, ImGui::GetColorU32(ImVec4(0.0f, 0.0f, 0.0f, 0.18f)), 32, 1.0f);

        if (groupHovered) {
            const ImU32 gcol = ImGui::GetColorU32(ImVec4(0.16f, 0.08f, 0.02f, 0.66f));
            if (glyph == 0) {
                const float k = 2.4f;
                d->AddLine(ImVec2(center.x - k, center.y - k), ImVec2(center.x + k, center.y + k), gcol, 1.4f);
                d->AddLine(ImVec2(center.x - k, center.y + k), ImVec2(center.x + k, center.y - k), gcol, 1.4f);
            }
            else if (glyph == 1) {
                d->AddLine(ImVec2(center.x - 2.6f, center.y), ImVec2(center.x + 2.6f, center.y), gcol, 1.4f);
            }
            else {
                d->AddLine(ImVec2(center.x - 2.6f, center.y), ImVec2(center.x + 2.6f, center.y), gcol, 1.4f);
                d->AddLine(ImVec2(center.x, center.y - 2.6f), ImVec2(center.x, center.y + 2.6f), gcol, 1.4f);
            }
        }

        return clicked;
    }

    static void DrawTitleBar(const ImVec2& winPos, const ImVec2& winSize) {
        ImDrawList* d = ImGui::GetWindowDrawList();

        const float cy = winPos.y + kTitleH * 0.5f;
        const float r = 6.0f;
        const float spacing = 20.0f;
        const float firstX = winPos.x + kMarginX + r;

        const ImVec2 dot0(firstX, cy);
        const ImVec2 dot1(firstX + spacing, cy);
        const ImVec2 dot2(firstX + spacing * 2.0f, cy);

        const bool groupHovered = ImGui::IsMouseHoveringRect(
            ImVec2(dot0.x - r, cy - r), ImVec2(dot2.x + r, cy + r));

        const float dragStartX = dot2.x + r + 14.0f;
        ImGui::SetCursorScreenPos(ImVec2(dragStartX, winPos.y));
        ImGui::InvisibleButton("##titlebar",
            ImVec2(ImMax(winSize.x - (dragStartX - winPos.x), 24.0f), kTitleH));

        if (ImGui::IsItemActive()) {
            HWND hwnd = LoaderApp::Window();
            if (hwnd) {
                if (!g_dragging) {
                    POINT cursor{};
                    RECT rect{};
                    GetCursorPos(&cursor);
                    GetWindowRect(hwnd, &rect);
                    g_grabOffset.x = cursor.x - rect.left;
                    g_grabOffset.y = cursor.y - rect.top;
                    g_dragging = true;
                }
                POINT cursor{};
                GetCursorPos(&cursor);
                SetWindowPos(hwnd, nullptr,
                    cursor.x - g_grabOffset.x, cursor.y - g_grabOffset.y,
                    0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
            }
        }
        else {
            g_dragging = false;
        }

        ImFont* titleFont = Style::Medium();
        const float titleSize = 13.5f;
        const ImVec2 titleDim = titleFont->CalcTextSizeA(titleSize, FLT_MAX, 0.0f, "Lavender");
        d->AddText(titleFont, titleSize,
            ImVec2(winPos.x + winSize.x * 0.5f - titleDim.x * 0.5f, cy - titleDim.y * 0.5f),
            ImGui::GetColorU32(ImVec4(1.0f, 1.0f, 1.0f, 0.82f)), "Lavender");

        if (TrafficDot("##close", dot0, ImVec4(1.00f, 0.37f, 0.34f, 1.0f), 0, groupHovered))
            LoaderApp::RequestClose();
        if (TrafficDot("##min", dot1, ImVec4(0.99f, 0.74f, 0.18f, 1.0f), 1, groupHovered))
            LoaderApp::RequestMinimize();

        const ImVec4 zoom = LoaderApp::IsAlwaysOnTop()
            ? ImVec4(0.16f, 0.80f, 0.28f, 1.0f)
            : ImVec4(0.15f, 0.72f, 0.24f, 1.0f);
        if (TrafficDot("##zoom", dot2, zoom, 2, groupHovered))
            LoaderApp::SetAlwaysOnTop(!LoaderApp::IsAlwaysOnTop());
    }

    static void Hairline(float x0, float x1, float y) {
        ImGui::GetWindowDrawList()->AddLine(ImVec2(x0, y), ImVec2(x1, y),
            ImGui::GetColorU32(ImVec4(1.0f, 1.0f, 1.0f, 0.09f)), 1.0f);
    }

    static bool AccentButton(const char* label, float x, float y, float w, float h, bool enabled) {
        ImGui::SetCursorScreenPos(ImVec2(x, y));
        ImGui::InvisibleButton(label, ImVec2(w, h));
        const bool hovered = ImGui::IsItemHovered();
        const bool active = ImGui::IsItemActive();
        const bool clicked = ImGui::IsItemClicked() && enabled;

        ImVec4 col = Style::Accent;
        if (!enabled) col = ImVec4(col.x * 0.55f, col.y * 0.55f, col.z * 0.55f, 0.75f);
        else if (active) col = Style::AccentDim;
        else if (hovered) col = ImVec4(ImMin(1.0f, col.x + 0.08f), ImMin(1.0f, col.y + 0.08f), ImMin(1.0f, col.z + 0.04f), 1.0f);

        ImDrawList* d = ImGui::GetWindowDrawList();
        d->AddRectFilled(ImVec2(x, y), ImVec2(x + w, y + h), ImGui::GetColorU32(col), 10.0f);
        d->AddRect(ImVec2(x, y), ImVec2(x + w, y + h),
            ImGui::GetColorU32(ImVec4(1.0f, 1.0f, 1.0f, 0.14f)), 10.0f, 0, 1.0f);

        ImFont* font = Style::Medium();
        const float fs = 15.0f;
        const ImVec2 ts = font->CalcTextSizeA(fs, FLT_MAX, 0.0f, label);
        d->AddText(font, fs,
            ImVec2(x + w * 0.5f - ts.x * 0.5f, y + h * 0.5f - ts.y * 0.5f),
            ImGui::GetColorU32(ImVec4(1.0f, 1.0f, 1.0f, enabled ? 1.0f : 0.6f)), label);

        return clicked;
    }

    static bool Field(const char* label, const char* id, const char* hint,
        char* buf, size_t size, float x, float y, float w) {
        ImGui::GetWindowDrawList()->AddText(Style::Regular(), 11.0f, ImVec2(x, y),
            ImGui::GetColorU32(ImVec4(1.0f, 1.0f, 1.0f, 0.42f)), label);

        ImGui::SetCursorScreenPos(ImVec2(x, y + 17.0f));
        ImGui::SetNextItemWidth(w);

        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(12.0f, 9.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 8.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f);
        ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(1.0f, 1.0f, 1.0f, 0.07f));
        ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, ImVec4(1.0f, 1.0f, 1.0f, 0.10f));
        ImGui::PushStyleColor(ImGuiCol_FrameBgActive, ImVec4(1.0f, 1.0f, 1.0f, 0.12f));
        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(1.0f, 1.0f, 1.0f, 0.12f));
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 1.0f, 1.0f, 0.95f));
        ImGui::PushStyleColor(ImGuiCol_TextDisabled, ImVec4(1.0f, 1.0f, 1.0f, 0.35f));

        const bool changed = ImGui::InputTextWithHint(id, hint ? hint : "", buf, size);
        const bool submit = ImGui::IsItemFocused() && ImGui::IsKeyPressed(ImGuiKey_Enter, false);

        ImGui::PopStyleColor(6);
        ImGui::PopStyleVar(3);
        return changed || submit;
    }

    static bool ToggleRow(const char* id, float x, float y, float w, const char* label, bool* v) {
        const float rowH = 40.0f;
        ImGui::SetCursorScreenPos(ImVec2(x, y));
        ImGui::InvisibleButton(id, ImVec2(w, rowH));
        const bool hovered = ImGui::IsItemHovered();
        const bool clicked = ImGui::IsItemClicked();
        if (clicked) *v = !*v;

        ImDrawList* d = ImGui::GetWindowDrawList();
        ImFont* f = Style::Regular();

        const float trackW = 38.0f;
        const float trackH = 22.0f;
        const float tx = x + w - trackW;
        const float ty = y + rowH * 0.5f - trackH * 0.5f;

        g_consoleAnim += ((*v ? 1.0f : 0.0f) - g_consoleAnim) * ImMin(1.0f, ImGui::GetIO().DeltaTime * 18.0f);

        const ImVec4 onCol = Style::Accent;
        const ImVec4 offCol = ImVec4(1.0f, 1.0f, 1.0f, 0.16f);
        ImVec4 track(
            offCol.x + (onCol.x - offCol.x) * g_consoleAnim,
            offCol.y + (onCol.y - offCol.y) * g_consoleAnim,
            offCol.z + (onCol.z - offCol.z) * g_consoleAnim,
            offCol.w + (onCol.w - offCol.w) * g_consoleAnim);

        d->AddRectFilled(ImVec2(tx, ty), ImVec2(tx + trackW, ty + trackH),
            ImGui::GetColorU32(track), trackH * 0.5f);

        const float knobR = 9.0f;
        const float knobX = tx + knobR + 2.0f + (trackW - (knobR + 2.0f) * 2.0f) * g_consoleAnim;
        d->AddCircleFilled(ImVec2(knobX, ty + trackH * 0.5f), knobR,
            ImGui::GetColorU32(ImVec4(1.0f, 1.0f, 1.0f, 1.0f)), 24);

        const ImU32 lcol = ImGui::GetColorU32(
            hovered ? ImVec4(1.0f, 1.0f, 1.0f, 0.98f) : ImVec4(1.0f, 1.0f, 1.0f, 0.90f));
        TextLeft(d, f, 14.0f, ImVec2(x, y + rowH * 0.5f - 8.0f), lcol, label);

        return clicked;
    }

    static void ValueRow(float x, float y, float w, const char* label, const char* value) {
        const float rowH = 34.0f;
        ImGui::SetCursorScreenPos(ImVec2(x, y));
        ImGui::Dummy(ImVec2(w, rowH));

        ImDrawList* d = ImGui::GetWindowDrawList();
        ImFont* f = Style::Regular();
        const float ty = y + rowH * 0.5f - 8.0f;

        TextLeft(d, f, 14.0f, ImVec2(x, ty),
            ImGui::GetColorU32(ImVec4(1.0f, 1.0f, 1.0f, 0.90f)), label);
        TextRight(d, f, 14.0f, x + w, ty,
            ImGui::GetColorU32(ImVec4(1.0f, 1.0f, 1.0f, 0.52f)), value);
    }

    static bool TextButton(const char* label, float x, float y, float h) {
        ImFont* f = Style::Regular();
        const float size = 12.5f;
        const ImVec2 dim = f->CalcTextSizeA(size, FLT_MAX, 0.0f, label);

        ImGui::SetCursorScreenPos(ImVec2(x, y));
        ImGui::InvisibleButton(label, ImVec2(dim.x + 4.0f, h));
        const bool hovered = ImGui::IsItemHovered();
        const bool clicked = ImGui::IsItemClicked();

        ImGui::GetWindowDrawList()->AddText(f, size, ImVec2(x, y + h * 0.5f - dim.y * 0.5f),
            ImGui::GetColorU32(hovered ? ImVec4(1.0f, 1.0f, 1.0f, 0.85f) : ImVec4(1.0f, 1.0f, 1.0f, 0.50f)),
            label);

        return clicked;
    }

    static bool CheckRow(const char* id, float x, float y, float w, const char* label, bool* v) {
        const float rowH = 22.0f;
        ImGui::SetCursorScreenPos(ImVec2(x, y));
        ImGui::InvisibleButton(id, ImVec2(w, rowH));
        const bool hovered = ImGui::IsItemHovered();
        const bool clicked = ImGui::IsItemClicked();
        if (clicked) *v = !*v;

        ImDrawList* d = ImGui::GetWindowDrawList();
        const float box = 15.0f;
        const float bx = x;
        const float by = y + rowH * 0.5f - box * 0.5f;

        const ImU32 fill = *v
            ? ImGui::GetColorU32(Style::Accent)
            : ImGui::GetColorU32(ImVec4(1.0f, 1.0f, 1.0f, hovered ? 0.14f : 0.08f));
        const ImU32 border = *v
            ? ImGui::GetColorU32(ImVec4(1.0f, 1.0f, 1.0f, 0.0f))
            : ImGui::GetColorU32(ImVec4(1.0f, 1.0f, 1.0f, hovered ? 0.26f : 0.18f));

        d->AddRectFilled(ImVec2(bx, by), ImVec2(bx + box, by + box), fill, 4.0f);
        d->AddRect(ImVec2(bx, by), ImVec2(bx + box, by + box), border, 4.0f, 0, 1.0f);

        if (*v) {
            const ImU32 glyph = ImGui::GetColorU32(ImVec4(1.0f, 1.0f, 1.0f, 1.0f));
            d->AddLine(ImVec2(bx + 3.4f, by + 7.7f), ImVec2(bx + 6.3f, by + 10.7f), glyph, 1.7f);
            d->AddLine(ImVec2(bx + 6.3f, by + 10.7f), ImVec2(bx + 11.6f, by + 4.7f), glyph, 1.7f);
        }

        d->AddText(Style::Regular(), 12.5f, ImVec2(bx + box + 9.0f, y + rowH * 0.5f - 8.0f),
            ImGui::GetColorU32(ImVec4(1.0f, 1.0f, 1.0f, hovered ? 0.92f : 0.70f)), label);

        return clicked;
    }

    static void DrawLogin(const ImVec2& winPos, const ImVec2& winEnd) {
        ImDrawList* d = ImGui::GetWindowDrawList();
        ImFont* regular = Style::Regular();
        ImFont* title = Style::Title();

        const float left = winPos.x + kMarginX;
        const float right = winEnd.x - kMarginX;
        const float rowW = right - left;

        const Auth::State state = Auth::GetState();
        const bool signingIn = state == Auth::State::SigningIn;

        float y = winPos.y + kTitleH + 24.0f;

        TextLeft(d, title, 20.0f, ImVec2(left, y),
            ImGui::GetColorU32(ImVec4(1.0f, 1.0f, 1.0f, 0.96f)), "Sign in");
        y += 30.0f;

        TextLeft(d, regular, 12.5f, ImVec2(left, y),
            ImGui::GetColorU32(ImVec4(1.0f, 1.0f, 1.0f, 0.50f)), "Enter your license key to continue");
        y += 26.0f;

        Field("LICENSE KEY", "##licensekey", "XXXX-XXXX-XXXX-XXXX",
            Auth::KeyBuffer(), Auth::KeyBufferSize(), left, y, rowW);
        y += 62.0f;

        CheckRow("##remember", left, y, 140.0f, "Remember me", Auth::RememberPtr());
        y += 30.0f;

        if (state == Auth::State::Failed) {
            const std::string msg = Auth::Message();
            if (!msg.empty())
                d->AddText(regular, 12.5f, ImVec2(left, y),
                    ImGui::GetColorU32(ImVec4(1.0f, 0.45f, 0.42f, 1.0f)),
                    msg.c_str(), nullptr, rowW);
        }

        const float buttonH = 44.0f;
        const bool enabled = !signingIn;
        if (AccentButton(signingIn ? "Signing in..." : "Sign in",
                left, winEnd.y - kMarginX - buttonH, rowW, buttonH, enabled)) {
            Auth::SignIn();
        }
    }

    static void DrawMain(const ImVec2& winPos, const ImVec2& winEnd) {
        ImDrawList* d = ImGui::GetWindowDrawList();
        ImFont* regular = Style::Regular();
        ImFont* title = Style::Title();

        const float left = winPos.x + kMarginX;
        const float right = winEnd.x - kMarginX;
        const float rowW = right - left;

        float y = winPos.y + kTitleH + 20.0f;

        TextLeft(d, regular, 11.0f, ImVec2(left, y),
            ImGui::GetColorU32(ImVec4(1.0f, 1.0f, 1.0f, 0.42f)), "STATUS");
        y += 17.0f;

        TextLeft(d, title, 20.0f, ImVec2(left, y),
            ImGui::GetColorU32(ImVec4(1.0f, 1.0f, 1.0f, 0.96f)), g_state);
        y += 27.0f;

        TextLeft(d, regular, 13.0f, ImVec2(left, y),
            ImGui::GetColorU32(ImVec4(1.0f, 1.0f, 1.0f, 0.50f)), g_hint);
        y += 24.0f;

        Hairline(left, right, y);
        y += 6.0f;

        ValueRow(left, y, rowW, "Target", "Steam / CS2");
        y += 34.0f;

        ToggleRow("##console", left, y, rowW, "Console", &g_debugConsole);

        const float buttonH = 44.0f;
        if (AccentButton("Inject", left, winEnd.y - kMarginX - 24.0f - buttonH, rowW, buttonH, true)) {
            g_state = "Not wired yet";
            g_hint = "Loader core lands next";
        }

        const float baseY = winEnd.y - kMarginX - 18.0f;
        const std::string key = Auth::LicenseKey();
        const std::string who = "Logged in as: \"" + key + "\"";
        TextLeft(d, regular, 11.5f, ImVec2(left, baseY),
            ImGui::GetColorU32(ImVec4(1.0f, 1.0f, 1.0f, 0.40f)), who.c_str());

        const float signOutW = regular->CalcTextSizeA(12.5f, FLT_MAX, 0.0f, "Sign out").x + 4.0f;
        if (TextButton("Sign out", right - signOutW, baseY - 3.0f, 18.0f))
            Auth::SignOut();
    }

    void Initialize() {
        g_state = "Ready";
        g_hint = "Ready to inject";
        g_debugConsole = false;
        g_dragging = false;
        g_consoleAnim = 0.0f;
    }

    void Shutdown() {
    }

    void Draw() {
        ImGuiIO& io = ImGui::GetIO();

        ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
        ImGui::SetNextWindowSize(io.DisplaySize);

        const ImGuiWindowFlags flags =
            ImGuiWindowFlags_NoTitleBar |
            ImGuiWindowFlags_NoResize |
            ImGuiWindowFlags_NoMove |
            ImGuiWindowFlags_NoCollapse |
            ImGuiWindowFlags_NoScrollbar |
            ImGuiWindowFlags_NoScrollWithMouse |
            ImGuiWindowFlags_NoBringToFrontOnFocus |
            ImGuiWindowFlags_NoSavedSettings |
            ImGuiWindowFlags_NoBackground;

        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
        ImGui::Begin("##loader_root", nullptr, flags);

        const ImVec2 winPos = ImGui::GetWindowPos();
        const ImVec2 winSize = ImGui::GetWindowSize();
        const ImVec2 winEnd(winPos.x + winSize.x, winPos.y + winSize.y);
        ImDrawList* d = ImGui::GetWindowDrawList();

        ID3D11ShaderResourceView* srv = Backdrop::SRV();
        if (Backdrop::Ready() && srv) {
            d->AddImage((ImTextureID)(intptr_t)srv, winPos, winEnd);
        }
        else {
            d->AddRectFilled(winPos, winEnd, ImGui::GetColorU32(ImVec4(0.08f, 0.08f, 0.10f, 1.0f)));
        }

        d->AddRectFilled(winPos, winEnd, ImGui::GetColorU32(ImVec4(0.05f, 0.05f, 0.07f, 0.20f)));
        d->AddRectFilledMultiColor(winPos, winEnd,
            ImGui::GetColorU32(ImVec4(1.0f, 1.0f, 1.0f, 0.10f)),
            ImGui::GetColorU32(ImVec4(1.0f, 1.0f, 1.0f, 0.10f)),
            ImGui::GetColorU32(ImVec4(0.0f, 0.0f, 0.0f, 0.10f)),
            ImGui::GetColorU32(ImVec4(0.0f, 0.0f, 0.0f, 0.10f)));
        d->AddRect(
            ImVec2(winPos.x + 0.5f, winPos.y + 0.5f),
            ImVec2(winEnd.x - 0.5f, winEnd.y - 0.5f),
            ImGui::GetColorU32(ImVec4(1.0f, 1.0f, 1.0f, 0.11f)), kRadius - 2.0f, 0, 1.0f);

        DrawTitleBar(winPos, winSize);

        if (Auth::GetState() == Auth::State::SignedIn)
            DrawMain(winPos, winEnd);
        else
            DrawLogin(winPos, winEnd);

        ImGui::End();
        ImGui::PopStyleVar();
    }

}
