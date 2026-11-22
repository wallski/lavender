#include "pch.h"
#include "imgui.h"
#include "imgui_impl_win32.h"
#include "imgui_impl_dx11.h"
#include "render/Style.h"
#include "loader/Glass.h"
#include "loader/Backdrop.h"
#include "loader/LoaderUI.h"
#include "loader/LoaderApp.h"
#include "loader/Auth.h"
#include <cstdlib>
#include <cstdio>

static ID3D11Device*           g_device = nullptr;
static ID3D11DeviceContext*    g_context = nullptr;
static IDXGISwapChain*         g_swapChain = nullptr;
static ID3D11RenderTargetView* g_renderTarget = nullptr;
static HWND                    g_hwnd = nullptr;
static bool                    g_minimized = false;
static bool                    g_alwaysOnTop = false;

static constexpr int kWindowWidth = 600;
static constexpr int kWindowHeight = 340;
static constexpr int kWindowRadius = 12;

static void WriteBmp(const char* path, const uint8_t* bgra, int w, int h, int pitch) {
    const int rowSize = ((w * 3) + 3) & ~3;
    const uint32_t dataSize = (uint32_t)(rowSize * h);

    BITMAPFILEHEADER fh{};
    fh.bfType = 0x4D42;
    fh.bfOffBits = sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER);
    fh.bfSize = fh.bfOffBits + dataSize;

    BITMAPINFOHEADER ih{};
    ih.biSize = sizeof(BITMAPINFOHEADER);
    ih.biWidth = w;
    ih.biHeight = h;
    ih.biPlanes = 1;
    ih.biBitCount = 24;
    ih.biCompression = BI_RGB;
    ih.biSizeImage = dataSize;

    FILE* f = nullptr;
    fopen_s(&f, path, "wb");
    if (!f) return;
    fwrite(&fh, sizeof(fh), 1, f);
    fwrite(&ih, sizeof(ih), 1, f);

    std::vector<uint8_t> row((size_t)rowSize, 0);
    for (int y = h - 1; y >= 0; --y) {
        const uint8_t* src = bgra + (size_t)y * pitch;
        for (int x = 0; x < w; ++x) {
            row[(size_t)x * 3 + 0] = src[(size_t)x * 4 + 0];
            row[(size_t)x * 3 + 1] = src[(size_t)x * 4 + 1];
            row[(size_t)x * 3 + 2] = src[(size_t)x * 4 + 2];
        }
        fwrite(row.data(), (size_t)rowSize, 1, f);
    }
    fclose(f);
}

static void DumpBackbuffer(const char* path) {
    ID3D11Texture2D* back = nullptr;
    if (FAILED(g_swapChain->GetBuffer(0, __uuidof(ID3D11Texture2D), (void**)&back)) || !back) return;

    D3D11_TEXTURE2D_DESC desc{};
    back->GetDesc(&desc);
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    desc.MiscFlags = 0;

    ID3D11Texture2D* staging = nullptr;
    if (SUCCEEDED(g_device->CreateTexture2D(&desc, nullptr, &staging))) {
        g_context->CopyResource(staging, back);
        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (SUCCEEDED(g_context->Map(staging, 0, D3D11_MAP_READ, 0, &mapped))) {
            WriteBmp(path, (const uint8_t*)mapped.pData,
                (int)desc.Width, (int)desc.Height, (int)mapped.RowPitch);
            g_context->Unmap(staging, 0);
        }
        staging->Release();
    }
    back->Release();
}

namespace LoaderApp {

    HWND Window() { return g_hwnd; }

    void RequestMinimize() {
        if (g_hwnd) ShowWindow(g_hwnd, SW_MINIMIZE);
    }

    void RequestClose() {
        if (g_hwnd) PostMessageA(g_hwnd, WM_CLOSE, 0, 0);
    }

    bool IsAlwaysOnTop() { return g_alwaysOnTop; }

    void SetAlwaysOnTop(bool on) {
        if (!g_hwnd) return;
        g_alwaysOnTop = on;
        SetWindowPos(g_hwnd, on ? HWND_TOPMOST : HWND_NOTOPMOST,
            0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }

}

static void CreateRenderTarget() {
    ID3D11Texture2D* backBuffer = nullptr;
    if (SUCCEEDED(g_swapChain->GetBuffer(0, __uuidof(ID3D11Texture2D), (void**)&backBuffer)) && backBuffer) {
        g_device->CreateRenderTargetView(backBuffer, nullptr, &g_renderTarget);
        backBuffer->Release();
    }
}

static void CleanupRenderTarget() {
    if (g_renderTarget) { g_renderTarget->Release(); g_renderTarget = nullptr; }
}

static bool CreateDeviceD3D(HWND hwnd, UINT width, UINT height) {
    DXGI_SWAP_CHAIN_DESC sd{};
    sd.BufferCount = 2;
    sd.BufferDesc.Width = width;
    sd.BufferDesc.Height = height;
    sd.BufferDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    sd.BufferDesc.RefreshRate.Numerator = 60;
    sd.BufferDesc.RefreshRate.Denominator = 1;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = hwnd;
    sd.SampleDesc.Count = 1;
    sd.Windowed = TRUE;
    sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;

    const D3D_FEATURE_LEVEL levels[] = { D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0 };
    D3D_FEATURE_LEVEL obtained{};

    HRESULT hr = D3D11CreateDeviceAndSwapChain(
        nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0,
        levels, 2, D3D11_SDK_VERSION, &sd,
        &g_swapChain, &g_device, &obtained, &g_context);

    if (hr == E_INVALIDARG) {
        hr = D3D11CreateDeviceAndSwapChain(
            nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0,
            &levels[1], 1, D3D11_SDK_VERSION, &sd,
            &g_swapChain, &g_device, &obtained, &g_context);
    }

    if (FAILED(hr) || !g_device || !g_context || !g_swapChain) return false;

    CreateRenderTarget();
    return g_renderTarget != nullptr;
}

static void CleanupDeviceD3D() {
    CleanupRenderTarget();
    if (g_swapChain) { g_swapChain->Release(); g_swapChain = nullptr; }
    if (g_context)   { g_context->Release();   g_context = nullptr; }
    if (g_device)    { g_device->Release();    g_device = nullptr; }
}

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

static LRESULT WINAPI LoaderWndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (ImGui_ImplWin32_WndProcHandler(hWnd, msg, wParam, lParam))
        return TRUE;

    switch (msg) {
    case WM_SIZE:
        if (wParam == SIZE_MINIMIZED) {
            g_minimized = true;
            return 0;
        }
        g_minimized = false;
        if (g_device && g_swapChain) {
            CleanupRenderTarget();
            g_swapChain->ResizeBuffers(0, (UINT)LOWORD(lParam), (UINT)HIWORD(lParam),
                DXGI_FORMAT_UNKNOWN, 0);
            CreateRenderTarget();
            Glass::ApplyShape(hWnd, kWindowRadius);
        }
        return 0;

    case WM_SYSCOMMAND:
        if ((wParam & 0xfff0) == SC_KEYMENU)
            return 0;
        break;

    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }

    return DefWindowProcA(hWnd, msg, wParam, lParam);
}

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, LPWSTR, int) {
    ImGui_ImplWin32_EnableDpiAwareness();

    WNDCLASSEXA wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_CLASSDC;
    wc.lpfnWndProc = LoaderWndProc;
    wc.hInstance = hInstance;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.lpszClassName = "LavenderLoaderWnd";
    UnregisterClassA(wc.lpszClassName, hInstance);
    RegisterClassExA(&wc);

    const int posX = (GetSystemMetrics(SM_CXSCREEN) - kWindowWidth) / 2;
    const int posY = (GetSystemMetrics(SM_CYSCREEN) - kWindowHeight) / 2;

    g_hwnd = CreateWindowExA(
        WS_EX_APPWINDOW, wc.lpszClassName, "Lavender",
        WS_POPUP, posX, posY, kWindowWidth, kWindowHeight,
        nullptr, nullptr, hInstance, nullptr);

    if (!g_hwnd) {
        UnregisterClassA(wc.lpszClassName, hInstance);
        return 1;
    }

    SetWindowDisplayAffinity(g_hwnd, 0x00000011);
    Glass::ApplyShape(g_hwnd, kWindowRadius);

    if (!CreateDeviceD3D(g_hwnd, (UINT)kWindowWidth, (UINT)kWindowHeight)) {
        CleanupDeviceD3D();
        DestroyWindow(g_hwnd);
        UnregisterClassA(wc.lpszClassName, hInstance);
        return 1;
    }

    Backdrop::Initialize(g_device);

    ShowWindow(g_hwnd, SW_SHOWDEFAULT);
    UpdateWindow(g_hwnd);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.IniFilename = nullptr;

    Style::LoadFonts();
    Style::Apply();

    ImGui_ImplWin32_Init(g_hwnd);
    ImGui_ImplDX11_Init(g_device, g_context);

    LoaderUI::Initialize();
    Auth::Initialize();

    char* dumpPath = nullptr;
    size_t dumpLen = 0;
    _dupenv_s(&dumpPath, &dumpLen, "LAVENDER_LOADER_DUMP");

    bool running = true;
    int frameIndex = 0;
    bool dumped = false;
    while (running) {
        MSG msg;
        while (PeekMessageA(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageA(&msg);
            if (msg.message == WM_QUIT) running = false;
        }
        if (!running) break;

        if (g_minimized || !g_device || !g_context || !g_swapChain) {
            Sleep(10);
            continue;
        }

        Backdrop::Capture(g_hwnd, g_device, g_context);

        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();

        LoaderUI::Draw();

        ImGui::Render();

        const float clear[4] = { 0.06f, 0.06f, 0.08f, 1.0f };
        g_context->OMSetRenderTargets(1, &g_renderTarget, nullptr);
        g_context->ClearRenderTargetView(g_renderTarget, clear);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());

        if (dumpPath && !dumped && frameIndex == 180) {
            DumpBackbuffer(dumpPath);
            dumped = true;
        }
        frameIndex++;

        const HRESULT present = g_swapChain->Present(1, 0);
        if (present == DXGI_ERROR_DEVICE_REMOVED || present == DXGI_ERROR_DEVICE_RESET)
            running = false;
    }

    if (dumpPath) free(dumpPath);

    Auth::Shutdown();
    LoaderUI::Shutdown();
    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();

    Backdrop::Shutdown();
    CleanupDeviceD3D();
    if (g_hwnd) { DestroyWindow(g_hwnd); g_hwnd = nullptr; }
    UnregisterClassA(wc.lpszClassName, hInstance);
    return 0;
}
