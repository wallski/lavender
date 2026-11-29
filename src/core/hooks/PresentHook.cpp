#include "pch.h"
#include "PresentHook.h"
#include "render/Renderer.h"
#include "../diagnostics/Perf.h"
#include "../diagnostics/Crash.h"
#include <vector>

namespace PresentHook {

    using PresentFn = HRESULT(__stdcall*)(IDXGISwapChain*, UINT, UINT);
    using Present1Fn = HRESULT(__stdcall*)(IDXGISwapChain1*, UINT, UINT, const DXGI_PRESENT_PARAMETERS*);

    static void**      g_vtable = nullptr;
    static PresentFn   o_Present = nullptr;
    static Present1Fn  o_Present1 = nullptr;
    static bool        g_patched = false;
    static int         g_patchedEntries = 0;

    static volatile LONG g_presentCount = 0;
    static volatile LONG g_present1Count = 0;
    static bool          g_rendererInitAttempted = false;

    LONG   GetPresentCount() { return g_presentCount; }
    LONG   GetPresent1Count() { return g_present1Count; }
    size_t GetHookCount() { return g_patched ? 1 : 0; }

    HRESULT __stdcall hkPresent(IDXGISwapChain* sc, UINT si, UINT fl) {
        InterlockedIncrement(&g_presentCount);

        static volatile LONG64 s_beatTick = 0;
        const LONG64 now = static_cast<LONG64>(GetTickCount64());
        if (now - s_beatTick >= 500) {
            s_beatTick = now;
            Crash::Beat("present");
        }

        if (!g_rendererInitAttempted) {
            g_rendererInitAttempted = true;
            Renderer::Initialize(sc);
        }
        Renderer::RenderFrame();

        const long long presentStart = Perf::Now();
        const HRESULT result = o_Present(sc, si, fl);
        Perf::Add(Perf::Slot::Present, Perf::Now() - presentStart);
        return result;
    }

    HRESULT __stdcall hkPresent1(IDXGISwapChain1* sc, UINT si, UINT fl, const DXGI_PRESENT_PARAMETERS* pp) {
        InterlockedIncrement(&g_present1Count);

        const long long presentStart = Perf::Now();
        const HRESULT result = o_Present1(sc, si, fl, pp);
        Perf::Add(Perf::Slot::Present, Perf::Now() - presentStart);
        return result;
    }

    static bool IsExecutablePointer(const void* p) {
        if (!p) return false;

        MEMORY_BASIC_INFORMATION mbi;
        if (VirtualQuery(p, &mbi, sizeof(mbi)) != sizeof(mbi)) return false;
        if (mbi.State != MEM_COMMIT) return false;
        if (mbi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) return false;

        const DWORD exec = PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
        return (mbi.Protect & exec) != 0;
    }

    static int VtableLength(void** vtable) {
        int count = 0;
        while (count < 64 && IsExecutablePointer(vtable[count])) count++;
        return count;
    }

    static bool PatchPresent(void** target, int entries, void* present, PresentFn* outPresent) {
        if (!target || entries <= 8) return false;

        const uintptr_t base = reinterpret_cast<uintptr_t>(target) & ~static_cast<uintptr_t>(0xFFF);
        const SIZE_T span = (reinterpret_cast<uintptr_t>(target) + 9 * sizeof(void*) - base);

        DWORD oldProtect = 0;
        if (!VirtualProtect(reinterpret_cast<void*>(base), span, PAGE_READWRITE, &oldProtect)) return false;

        *outPresent = reinterpret_cast<PresentFn>(target[8]);
        target[8] = present;

        VirtualProtect(reinterpret_cast<void*>(base), span, oldProtect, &oldProtect);
        FlushInstructionCache(GetCurrentProcess(), target, 9 * sizeof(void*));
        return true;
    }

    bool Initialize() {
        WNDCLASSEXA wc = { 0 };
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = DefWindowProcA;
        wc.hInstance = GetModuleHandleA(nullptr);
        wc.lpszClassName = "LavenderDummyWnd";
        RegisterClassExA(&wc);

        HWND hWnd = CreateWindowExA(0, "LavenderDummyWnd", "", WS_OVERLAPPEDWINDOW,
            0, 0, 100, 100, nullptr, nullptr, wc.hInstance, nullptr);
        if (!hWnd) {
            UnregisterClassA("LavenderDummyWnd", wc.hInstance);
            return false;
        }

        DXGI_SWAP_CHAIN_DESC scd = { 0 };
        scd.BufferCount = 1;
        scd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        scd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        scd.OutputWindow = hWnd;
        scd.SampleDesc.Count = 1;
        scd.Windowed = TRUE;
        scd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;

        IDXGISwapChain* dummy = nullptr;
        ID3D11Device* dev = nullptr;
        ID3D11DeviceContext* ctx = nullptr;
        D3D_FEATURE_LEVEL fl;

        HRESULT hr = D3D11CreateDeviceAndSwapChain(
            nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0,
            nullptr, 0, D3D11_SDK_VERSION,
            &scd, &dummy, &dev, &fl, &ctx);

        if (FAILED(hr) || !dummy) {
            if (hWnd) DestroyWindow(hWnd);
            UnregisterClassA("LavenderDummyWnd", wc.hInstance);
            return false;
        }

        void** vtable = *reinterpret_cast<void***>(dummy);

        if (ctx) ctx->Release();
        if (dev) dev->Release();
        if (dummy) dummy->Release();
        DestroyWindow(hWnd);
        UnregisterClassA("LavenderDummyWnd", wc.hInstance);

        if (!vtable) return false;

        const int length = VtableLength(vtable);
        if (length <= 8) return false;

        if (!PatchPresent(vtable, length, reinterpret_cast<void*>(hkPresent), &o_Present)) {
            return false;
        }

        g_vtable = vtable;
        g_patchedEntries = 9;
        g_patched = true;
        return true;
    }

    void Shutdown() {
        if (g_patched && g_vtable) {
            const uintptr_t base = reinterpret_cast<uintptr_t>(g_vtable) & ~static_cast<uintptr_t>(0xFFF);
            const SIZE_T span = (reinterpret_cast<uintptr_t>(g_vtable) + static_cast<SIZE_T>(g_patchedEntries) * sizeof(void*) - base);

            DWORD oldProtect = 0;
            if (VirtualProtect(reinterpret_cast<void*>(base), span, PAGE_READWRITE, &oldProtect)) {
                g_vtable[8] = reinterpret_cast<void*>(o_Present);
                VirtualProtect(reinterpret_cast<void*>(base), span, oldProtect, &oldProtect);
                FlushInstructionCache(GetCurrentProcess(), g_vtable, static_cast<SIZE_T>(g_patchedEntries) * sizeof(void*));
            }
            g_patched = false;
        }
        g_vtable = nullptr;
        Renderer::Shutdown();
    }
}
