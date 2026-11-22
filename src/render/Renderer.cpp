#include "pch.h"
#include "Renderer.h"
#include "Menu.h"
#include "Style.h"
#include "Blur.h"
#include "imgui.h"
#include "imgui_internal.h"
#include "imgui_impl_dx11.h"
#include "imgui_impl_win32.h"
#include "../core/features/visuals/esp/Esp.h"
#include "../core/features/visuals/removals/Removals.h"
#include "../core/features/visuals/spotify/Spotify.h"
#include "../core/features/skins/SkinPreview.h"
#include "../core/features/visuals/bombtimer/BombTimer.h"
#include "../core/features/visuals/backtrack/Backtrack.h"
#include "../core/features/combat/CombatShared.h"
#include "../core/features/combat/Lagcomp.h"
#include "../core/features/visuals/grenade/Grenade.h"
#include "../core/features/visuals/grenade/GrenadeHelper.h"
#include "../core/features/movement/Movement.h"
#include "../core/features/movement/doli/doli_features.h"
#include "../core/features/movement/doli/doli_velocity_hud.h"
#include "../core/features/movement/doli/doli_indicators.h"
#include "../core/features/movement/doli/doli_pixelfinder.h"
#include "../core/features/combat/legit/Legit.h"
#include "../core/features/visuals/crosshair/PenCrosshair.h"
#include "../core/systems/systems.hpp"
#include "../config/OffsetConfig.h"
#include "../core/config/ConfigManager.h"
#include "../core/diagnostics/Perf.h"

LRESULT WINAPI ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace Renderer {

    static ID3D11Device* g_device = nullptr;
    static ID3D11DeviceContext* g_context = nullptr;
    static ID3D11RenderTargetView* g_renderTarget = nullptr;
    static IDXGISwapChain* g_swapChain = nullptr;
    static HWND                    g_window = nullptr;
    static WNDPROC                 g_originalWndProc = nullptr;
    static bool                    g_initialized = false;
    static bool                    g_menuOpen = true;
    static float                   g_alpha = 0.0f;
    static bool                    g_unloadRequested = false;
    static bool                    g_readyToUnload = false;

    static bool g_firstFrame = true;
    static bool g_prevMenuOpen = true;
    static bool g_hasSavedInputSystem = false;
    static uint8_t g_savedInputSystemRelative = 1;
    static POINT g_savedCursor = {};
    static bool g_hasSavedCursor = false;

    static volatile LONG g_useLagcomp = 0;

    void SetLagcompActive(bool active) {
        InterlockedExchange(&g_useLagcomp, active ? 1 : 0);
    }

    static bool IsValidPointer(uintptr_t p) {
        return p >= 0x10000 && p <= 0x00007FFFFFFFFFFF;
    }

    static LRESULT CALLBACK hkWndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
        if (g_menuOpen) {
            ImGui_ImplWin32_WndProcHandler(hWnd, msg, wParam, lParam);

            switch (msg) {
            case WM_MOUSEMOVE:
            case WM_LBUTTONDOWN:
            case WM_LBUTTONUP:
            case WM_LBUTTONDBLCLK:
            case WM_RBUTTONDOWN:
            case WM_RBUTTONUP:
            case WM_RBUTTONDBLCLK:
            case WM_MBUTTONDOWN:
            case WM_MBUTTONUP:
            case WM_MBUTTONDBLCLK:
            case WM_MOUSEWHEEL:
            case WM_MOUSEHWHEEL:
            case WM_XBUTTONDOWN:
            case WM_XBUTTONUP:
            case WM_XBUTTONDBLCLK:
            case WM_INPUT:
            case WM_KEYDOWN:
            case WM_KEYUP:
            case WM_CHAR:
            case WM_DEADCHAR:
            case WM_SYSKEYDOWN:
            case WM_SYSKEYUP:
            case WM_SYSCHAR:
            case WM_SYSDEADCHAR:
            case WM_UNICHAR:
            case WM_NCMOUSEMOVE:
            case WM_NCLBUTTONDOWN:
            case WM_NCLBUTTONUP:
            case WM_NCRBUTTONDOWN:
            case WM_NCRBUTTONUP:
            case WM_NCMBUTTONDOWN:
            case WM_NCMBUTTONUP:
                return TRUE;
            }
        }
        return CallWindowProcA(g_originalWndProc, hWnd, msg, wParam, lParam);
    }

    static void SetInputSystemRelative(bool relative) {
        if (!OffsetConfig::globals.dwInputSystem) return;

        __try {
            uintptr_t instance = OffsetConfig::globals.dwInputSystem;
            if (!IsValidPointer(instance)) return;

            void** vtable = *reinterpret_cast<void***>(instance);
            if (!IsValidPointer(reinterpret_cast<uintptr_t>(vtable))) return;

            uintptr_t fnAddr = reinterpret_cast<uintptr_t>(vtable[76]);
            if (!IsValidPointer(fnAddr)) return;

            auto setRelMouse = reinterpret_cast<void(*)(void*, bool)>(fnAddr);
            setRelMouse(reinterpret_cast<void*>(instance), relative);
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {}
    }

    static void SaveInputSystemState() {
        if (!OffsetConfig::globals.dwInputSystem) return;
        __try {
            uintptr_t instance = OffsetConfig::globals.dwInputSystem;
            if (!IsValidPointer(instance)) return;
            g_savedInputSystemRelative = *reinterpret_cast<uint8_t*>(instance + 84);
            g_hasSavedInputSystem = true;
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {}
    }

    static void ForceMouseUnlock() {
        SetInputSystemRelative(false);
        ClipCursor(nullptr);
        while (ShowCursor(TRUE) < 0) {}
        SetCursor(LoadCursor(nullptr, IDC_ARROW));
    }

    static void ForceMouseRestore() {
        SetInputSystemRelative(g_hasSavedInputSystem ? (g_savedInputSystemRelative != 0) : true);

        if (g_window) {
            RECT rect;
            GetWindowRect(g_window, &rect);
            ClipCursor(&rect);
        }
        while (ShowCursor(FALSE) >= 0) {}
    }

    static void UpdateMouseState() {
        if (g_firstFrame) {
            g_firstFrame = false;
            g_prevMenuOpen = g_menuOpen;
            if (g_menuOpen) {
                SaveInputSystemState();
                ForceMouseUnlock();
            }
            return;
        }

        if (g_menuOpen != g_prevMenuOpen) {
            if (g_menuOpen) {
                SaveInputSystemState();
                ForceMouseUnlock();
                if (g_hasSavedCursor) {
                    SetCursorPos(g_savedCursor.x, g_savedCursor.y);
                }
            }
            else {
                if (GetCursorPos(&g_savedCursor)) g_hasSavedCursor = true;
                ForceMouseRestore();
            }
            g_prevMenuOpen = g_menuOpen;
        }
    }

    static bool IsDeviceAlive() {
        if (!g_device) return false;
        __try {
            return g_device->GetDeviceRemovedReason() == S_OK;
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
            return false;
        }
    }

    static void CreateRenderTarget() {
        if (!g_swapChain || !g_device) return;

        ID3D11Texture2D* backBuffer = nullptr;
        HRESULT hr = g_swapChain->GetBuffer(0, __uuidof(ID3D11Texture2D), (void**)&backBuffer);
        if (SUCCEEDED(hr) && backBuffer) {
            g_device->CreateRenderTargetView(backBuffer, nullptr, &g_renderTarget);
            backBuffer->Release();
        }
    }

    static void DestroyRenderTarget() {
        if (g_renderTarget) {
            g_renderTarget->Release();
            g_renderTarget = nullptr;
        }
    }

    static constexpr int kGpuSlots = 5;
    static ID3D11Query* g_gpuDisjoint[kGpuSlots] = {};
    static ID3D11Query* g_gpuStart[kGpuSlots] = {};
    static ID3D11Query* g_gpuEnd[kGpuSlots] = {};
    static int  g_gpuSlot = 0;
    static int  g_gpuPending = 0;
    static bool g_gpuReady = false;

    static void InitGpuTimer() {
        if (g_gpuReady || !g_device) return;
        g_gpuReady = true;

        D3D11_QUERY_DESC timestamp{};
        timestamp.Query = D3D11_QUERY_TIMESTAMP;

        D3D11_QUERY_DESC disjoint{};
        disjoint.Query = D3D11_QUERY_TIMESTAMP_DISJOINT;

        for (int i = 0; i < kGpuSlots; ++i) {
            if (FAILED(g_device->CreateQuery(&timestamp, &g_gpuStart[i]))) g_gpuStart[i] = nullptr;
            if (FAILED(g_device->CreateQuery(&timestamp, &g_gpuEnd[i]))) g_gpuEnd[i] = nullptr;
            if (FAILED(g_device->CreateQuery(&disjoint, &g_gpuDisjoint[i]))) g_gpuDisjoint[i] = nullptr;
        }
    }

    static void ReleaseGpuTimer() {
        for (int i = 0; i < kGpuSlots; ++i) {
            if (g_gpuDisjoint[i]) { g_gpuDisjoint[i]->Release(); g_gpuDisjoint[i] = nullptr; }
            if (g_gpuStart[i]) { g_gpuStart[i]->Release(); g_gpuStart[i] = nullptr; }
            if (g_gpuEnd[i]) { g_gpuEnd[i]->Release(); g_gpuEnd[i] = nullptr; }
        }
        g_gpuSlot = 0;
        g_gpuPending = 0;
        g_gpuReady = false;
    }

    static void ReadGpuTimer() {
        if (g_gpuPending < kGpuSlots) return;

        const int slot = g_gpuSlot;
        if (!g_gpuDisjoint[slot] || !g_gpuStart[slot] || !g_gpuEnd[slot]) return;

        D3D11_QUERY_DATA_TIMESTAMP_DISJOINT disjoint{};
        if (g_context->GetData(g_gpuDisjoint[slot], &disjoint, sizeof(disjoint),
            D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK) return;
        if (disjoint.Disjoint || disjoint.Frequency == 0) return;

        UINT64 begin = 0;
        UINT64 end = 0;
        if (g_context->GetData(g_gpuStart[slot], &begin, sizeof(begin),
            D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK) return;
        if (g_context->GetData(g_gpuEnd[slot], &end, sizeof(end),
            D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK) return;
        if (end <= begin) return;

        Perf::AddMillis(Perf::Slot::Gpu, (double)(end - begin) * 1000.0 / (double)disjoint.Frequency);
    }

    static void BeginGpuTimer() {
        InitGpuTimer();
        const int slot = g_gpuSlot;
        if (!g_gpuDisjoint[slot] || !g_gpuStart[slot]) return;
        g_context->Begin(g_gpuDisjoint[slot]);
        g_context->End(g_gpuStart[slot]);
    }

    static void EndGpuTimer() {
        const int slot = g_gpuSlot;
        if (!g_gpuDisjoint[slot] || !g_gpuEnd[slot]) return;
        g_context->End(g_gpuEnd[slot]);
        g_context->End(g_gpuDisjoint[slot]);
        g_gpuSlot = (slot + 1) % kGpuSlots;
        if (g_gpuPending < kGpuSlots) g_gpuPending++;
    }

    bool Initialize(IDXGISwapChain* swapChain) {
        g_swapChain = swapChain;

        if (FAILED(swapChain->GetDevice(__uuidof(ID3D11Device), (void**)&g_device))) {
            return false;
        }
        g_device->GetImmediateContext(&g_context);

        DXGI_SWAP_CHAIN_DESC desc;
        swapChain->GetDesc(&desc);
        g_window = desc.OutputWindow;

        CreateRenderTarget();
        if (!g_renderTarget) return false;

        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
        io.IniFilename = nullptr;

        Style::LoadFonts();
        Style::Apply();

        ImGui_ImplWin32_Init(g_window);
        ImGui_ImplDX11_Init(g_device, g_context);
        Blur::Initialize(g_device);

        g_originalWndProc = (WNDPROC)SetWindowLongPtrA(g_window, GWLP_WNDPROC, (LONG_PTR)hkWndProc);

        g_initialized = true;
        g_alpha = 0.0f;
        return true;
    }

    void RenderFrame() {
        if (!g_initialized) return;
        if (!g_device || !g_context) return;
        if (!IsDeviceAlive()) return;

        const long long frameStart = Perf::Now();

        Perf::Frame();
        ReadGpuTimer();
        BeginGpuTimer();

        SkinPreview::BeginFrame();

        if (GetAsyncKeyState(Menu::GetMenuKey()) & 1) {
            g_menuOpen = !g_menuOpen;
        }

        UpdateMouseState();
        CombatShared::BeginFrame();

        ConfigManager::ProcessReapply();

        {
            Perf::Scope scopeSystems(Perf::Slot::Systems);

            if (systems::g_entities.is_empty()) {
                static ULONGLONG s_lastEntityRefresh = 0;
                const ULONGLONG now = GetTickCount64();
                if (now - s_lastEntityRefresh >= 250) {
                    s_lastEntityRefresh = now;
                    systems::g_entities.force_update();
                }
            }
            systems::g_local.update();

            {
                const auto s = systems::g_local.get();
                if (s.is_alive && s.pawn) {
                    const auto movement_services = [&]() -> std::uintptr_t {
                        __try {
                            return *reinterpret_cast<std::uintptr_t*>(s.pawn + OffsetConfig::fields.m_pMovementServices);
                        }
                        __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
                        }();
                    systems::g_prediction.capture_prestate(s.pawn, movement_services);
                }
                else {
                    systems::g_prediction.capture_prestate(0, 0);
                }
            }

            systems::g_view.update_matrix();
        }

        if (g_useLagcomp != 0) {
            Perf::Scope scopeLagcomp(Perf::Slot::Lagcomp);
            Lagcomp::Run();
        }

        Removals::Update();
        BombTimer::Update();

        {
            static bool s_wasInLevel = false;
            const bool nowInLevel = (CombatShared::GetLocalPawn() != 0);
            if (nowInLevel != s_wasInLevel) {
                Removals::OnLevelChange(nowInLevel);
                s_wasInLevel = nowInLevel;
            }
        }

        Legit::Tick();

        if (!g_renderTarget) return;

        if (g_menuOpen && !g_unloadRequested) {
            Blur::Capture(g_device, g_context, g_swapChain);
        }

        {
            Perf::Scope scopeImGui(Perf::Slot::ImGui);

            ImGui_ImplDX11_NewFrame();
            ImGui_ImplWin32_NewFrame();
            ImGui::NewFrame();
        }

        {
            Perf::Scope scope(Perf::Slot::Esp);
            Esp::Render();
        }
        Spotify::Render();
        Backtrack::Render();
        BombTimer::Render();
        Grenade::Render();
        GrenadeHelper::Render();
        Movement::Render();
        Doli::edgebugPathRender();
        Doli::blockbotRender();
        Doli::pixelfinderRender();
        Doli::velocityHudRender();
        Doli::Indicators::render();
        Doli::restoreCameraIfKept();
        PenCrosshair::RenderOverlay();

        float targetAlpha = (g_menuOpen && !g_unloadRequested) ? 1.0f : 0.0f;
        float dt = ImGui::GetIO().DeltaTime;
        float step = dt / Style::FadeDuration;
        if (g_alpha < targetAlpha) g_alpha = ImMin(targetAlpha, g_alpha + step);
        else                       g_alpha = ImMax(targetAlpha, g_alpha - step);

        if (g_alpha < 0.005f) {
            if (g_unloadRequested) g_readyToUnload = true;
        }
        else {
            Menu::Draw(g_alpha);
        }

        GrenadeHelper::DrawPopups();

        {
            Perf::Scope scopeDraw(Perf::Slot::ImGui);

            ImGui::Render();

            g_context->OMSetRenderTargets(1, &g_renderTarget, nullptr);
            ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
        }

        Perf::Add(Perf::Slot::Self, Perf::Now() - frameStart);
        EndGpuTimer();
        Perf::Tick();
    }

    void Shutdown() {
        if (!g_initialized) return;
        g_initialized = false;

        if (!g_prevMenuOpen) {
            ForceMouseRestore();
        }

        if (g_originalWndProc && g_window) {
            SetWindowLongPtrA(g_window, GWLP_WNDPROC, (LONG_PTR)g_originalWndProc);
            g_originalWndProc = nullptr;
        }

        ImGui_ImplDX11_Shutdown();
        ImGui_ImplWin32_Shutdown();
        Blur::Shutdown();
        ImGui::DestroyContext();

        DestroyRenderTarget();
        ReleaseGpuTimer();
        if (g_context) { g_context->Release(); g_context = nullptr; }
        if (g_device) { g_device->Release();  g_device = nullptr; }
    }

    bool IsMenuOpen() { return g_menuOpen; }
    void ToggleMenu() { g_menuOpen = !g_menuOpen; }
    void SetMenuOpen(bool open) { g_menuOpen = open; }
    void RequestUnload() { g_unloadRequested = true; }
    bool ShouldUnload() { return g_readyToUnload; }
    int  GetMenuKey() { return Menu::GetMenuKey(); }
    void SetMenuKey(int key) { Menu::SetMenuKey(key); }

    int  GetUnloadKey() { return Menu::GetUnloadKey(); }
    void SetUnloadKey(int key) { Menu::SetUnloadKey(key); }

    ID3D11Device* GetDevice() { return g_device; }
}   