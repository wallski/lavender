#include "pch.h"
#include "Style.h"

#ifdef LAVENDER_LOADER
#include "loader/resource.h"
#endif

namespace Style {

    ImVec4 Bg = ImVec4(0.110f, 0.110f, 0.118f, 0.72f);
    ImVec4 WindowTint = ImVec4(0.110f, 0.110f, 0.118f, 0.72f);
    ImVec4 SidebarTint = ImVec4(0.118f, 0.118f, 0.125f, 0.55f);
    ImVec4 Panel = ImVec4(0.110f, 0.110f, 0.118f, 0.62f);
    ImVec4 PanelHover = ImVec4(0.180f, 0.180f, 0.190f, 0.85f);
    ImVec4 CardBg = ImVec4(0.173f, 0.173f, 0.180f, 0.70f);
    ImVec4 CardBorder = ImVec4(1.0f, 1.0f, 1.0f, 0.08f);
    ImVec4 ControlBg = ImVec4(1.0f, 1.0f, 1.0f, 0.06f);
    ImVec4 ControlHover = ImVec4(1.0f, 1.0f, 1.0f, 0.11f);
    ImVec4 Border = ImVec4(1.0f, 1.0f, 1.0f, 0.10f);
    ImVec4 Separator = ImVec4(1.0f, 1.0f, 1.0f, 0.08f);
    ImVec4 Text = ImVec4(0.961f, 0.961f, 0.969f, 1.0f);
    ImVec4 TextMuted = ImVec4(0.596f, 0.596f, 0.616f, 1.0f);
    ImVec4 TextDim = ImVec4(0.388f, 0.388f, 0.400f, 1.0f);
    ImVec4 SwitchOff = ImVec4(1.0f, 1.0f, 1.0f, 0.18f);
#ifdef LAVENDER_LOADER
    ImVec4 Accent = ImVec4(0.039f, 0.518f, 1.0f, 1.0f);
    ImVec4 AccentDim = ImVec4(0.030f, 0.404f, 0.780f, 1.0f);
#else
    ImVec4 Accent = ImVec4(1.0f, 1.0f, 1.0f, 1.0f);
    ImVec4 AccentDim = ImVec4(0.78f, 0.78f, 0.78f, 1.0f);
#endif

    static ImFont* g_fontRegular = nullptr;
    static ImFont* g_fontMedium = nullptr;
    static ImFont* g_fontTitle = nullptr;

    ImFont* Regular() { return g_fontRegular; }
    ImFont* Medium() { return g_fontMedium; }
    ImFont* Title() { return g_fontTitle; }

    void SetAccent(float r, float g, float b) {
        Accent = ImVec4(r, g, b, 1.0f);
        AccentDim = ImVec4(r * 0.78f, g * 0.78f, b * 0.78f, 1.0f);
    }

    #ifndef LAVENDER_LOADER
    static std::string FindFontPath(const char* filename) {
        HMODULE hm = NULL;
        GetModuleHandleExA(
            GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            (LPCSTR)&FindFontPath, &hm);
        char path[MAX_PATH] = { 0 };
        GetModuleFileNameA(hm, path, MAX_PATH);
        std::string dir(path);
        size_t p = dir.find_last_of("\\/");
        if (p != std::string::npos) dir = dir.substr(0, p);

        for (int i = 0; i < 6; i++) {
            std::string candidate = dir + "\\ThirdParty\\fonts\\" + filename;
            std::ifstream test(candidate);
            if (test.is_open()) return candidate;
            size_t pos = dir.find_last_of("\\/");
            if (pos == std::string::npos) break;
            dir = dir.substr(0, pos);
        }
        return "";
    }
#endif

#ifdef LAVENDER_LOADER
    static std::vector<uint8_t> g_regularData;
    static std::vector<uint8_t> g_mediumData;

    static bool LoadResourceBytes(int id, std::vector<uint8_t>& out) {
        if (!out.empty()) return true;

        const HRSRC res = FindResourceA(nullptr, MAKEINTRESOURCEA(id), (LPCSTR)RT_RCDATA);
        if (!res) return false;

        const DWORD size = SizeofResource(nullptr, res);
        const HGLOBAL loaded = LoadResource(nullptr, res);
        const void* data = loaded ? LockResource(loaded) : nullptr;
        if (!data || size == 0) return false;

        out.assign((const uint8_t*)data, (const uint8_t*)data + size);
        return !out.empty();
    }
#endif

    void LoadFonts() {
        ImGuiIO& io = ImGui::GetIO();
        io.Fonts->Clear();

        ImFontConfig cfg;
        cfg.OversampleH = 2;
        cfg.OversampleV = 2;
        cfg.PixelSnapH = true;
        cfg.FontDataOwnedByAtlas = false;

#ifdef LAVENDER_LOADER
        const bool haveRegular = LoadResourceBytes(IDR_FONT_INTER_REGULAR, g_regularData);
        const bool haveMedium = LoadResourceBytes(IDR_FONT_INTER_MEDIUM, g_mediumData);

        if (haveRegular) {
            g_fontRegular = io.Fonts->AddFontFromMemoryTTF(
                g_regularData.data(), (int)g_regularData.size(), 15.0f, &cfg);
        }
        if (haveMedium) {
            g_fontMedium = io.Fonts->AddFontFromMemoryTTF(
                g_mediumData.data(), (int)g_mediumData.size(), 15.0f, &cfg);
            g_fontTitle = io.Fonts->AddFontFromMemoryTTF(
                g_mediumData.data(), (int)g_mediumData.size(), 19.0f, &cfg);
        }
#else
        std::string regularPath = FindFontPath("Inter-Regular.ttf");
        std::string mediumPath = FindFontPath("Inter-Medium.ttf");

        if (!regularPath.empty()) {
            g_fontRegular = io.Fonts->AddFontFromFileTTF(regularPath.c_str(), 15.0f, &cfg);
        }
        if (!mediumPath.empty()) {
            g_fontMedium = io.Fonts->AddFontFromFileTTF(mediumPath.c_str(), 15.0f, &cfg);
            g_fontTitle = io.Fonts->AddFontFromFileTTF(mediumPath.c_str(), 19.0f, &cfg);
        }
#endif

        if (!g_fontRegular) {
            const char* segoe = "C:\\Windows\\Fonts\\segoeui.ttf";
            std::ifstream test(segoe);
            if (test.is_open()) {
                g_fontRegular = io.Fonts->AddFontFromFileTTF(segoe, 15.0f, &cfg);
                if (!g_fontTitle) g_fontTitle = io.Fonts->AddFontFromFileTTF(segoe, 19.0f, &cfg);
            }
        }
        if (!g_fontRegular) {
            g_fontRegular = io.Fonts->AddFontDefault();
        }
        if (!g_fontMedium) g_fontMedium = g_fontRegular;
        if (!g_fontTitle) g_fontTitle = g_fontMedium;
    }

    void Apply() {
        ImGuiStyle& s = ImGui::GetStyle();

        s.WindowPadding = ImVec2(Padding, Padding);
        s.FramePadding = ImVec2(10, 6);
        s.ItemSpacing = ImVec2(8, 4);
        s.ItemInnerSpacing = ImVec2(6, 5);
        s.ScrollbarSize = 7.0f;
        s.GrabMinSize = 8.0f;

        s.WindowBorderSize = 0.0f;
        s.ChildBorderSize = 0.0f;
        s.PopupBorderSize = 1.0f;
        s.FrameBorderSize = 0.0f;

        s.WindowRounding = Rounding;
        s.ChildRounding = RoundingSm;
        s.FrameRounding = RoundingControl;
        s.PopupRounding = RoundingSm;
        s.ScrollbarRounding = RoundingSm;
        s.GrabRounding = RoundingControl;
        s.TabRounding = RoundingControl;

        ImVec4* c = s.Colors;
        c[ImGuiCol_Text] = Text;
        c[ImGuiCol_TextDisabled] = TextDim;
        c[ImGuiCol_WindowBg] = ImVec4(0, 0, 0, 0);
        c[ImGuiCol_ChildBg] = ImVec4(0, 0, 0, 0);
        c[ImGuiCol_PopupBg] = ImVec4(CardBg.x, CardBg.y, CardBg.z, 0.98f);
        c[ImGuiCol_Border] = Border;
        c[ImGuiCol_BorderShadow] = ImVec4(0, 0, 0, 0);
        c[ImGuiCol_FrameBg] = ControlBg;
        c[ImGuiCol_FrameBgHovered] = ControlHover;
        c[ImGuiCol_FrameBgActive] = ControlHover;
        c[ImGuiCol_TitleBg] = ImVec4(0, 0, 0, 0);
        c[ImGuiCol_TitleBgActive] = ImVec4(0, 0, 0, 0);
        c[ImGuiCol_MenuBarBg] = ImVec4(0, 0, 0, 0);
        c[ImGuiCol_ScrollbarBg] = ImVec4(0, 0, 0, 0);
        c[ImGuiCol_ScrollbarGrab] = Border;
        c[ImGuiCol_ScrollbarGrabHovered] = ControlHover;
        c[ImGuiCol_ScrollbarGrabActive] = Accent;
        c[ImGuiCol_CheckMark] = Accent;
        c[ImGuiCol_SliderGrab] = Accent;
        c[ImGuiCol_SliderGrabActive] = AccentDim;
        c[ImGuiCol_Button] = ControlBg;
        c[ImGuiCol_ButtonHovered] = ControlHover;
        c[ImGuiCol_ButtonActive] = Accent;
        c[ImGuiCol_Header] = ControlBg;
        c[ImGuiCol_HeaderHovered] = ControlHover;
        c[ImGuiCol_HeaderActive] = Accent;
        c[ImGuiCol_Separator] = Separator;
        c[ImGuiCol_ResizeGrip] = ImVec4(0, 0, 0, 0);
        c[ImGuiCol_ResizeGripHovered] = ImVec4(0, 0, 0, 0);
        c[ImGuiCol_ResizeGripActive] = ImVec4(0, 0, 0, 0);
        c[ImGuiCol_PlotLines] = Accent;
        c[ImGuiCol_PlotHistogram] = Accent;
        c[ImGuiCol_TextSelectedBg] = ImVec4(Accent.x, Accent.y, Accent.z, 0.35f);
        c[ImGuiCol_ModalWindowDimBg] = ImVec4(0, 0, 0, 0.4f);
        c[ImGuiCol_NavCursor] = ImVec4(0, 0, 0, 0);
        c[ImGuiCol_NavWindowingHighlight] = ImVec4(0, 0, 0, 0);
    }
}
