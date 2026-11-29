#include "pch.h"
#include "config/OffsetConfig.h"
#include "core/config/ConfigManager.h"
#include "core/diagnostics/Log.h"
#include "core/diagnostics/Crash.h"
#include "core/hooks/PresentHook.h"
#include "core/systems/systems.hpp"
#include "core/systems/Tracing.h"
#include "core/systems/GameEvents.h"
#include "core/hooks/CreateMoveHook.h"
#include "core/input/InputHelper.h"
#include "core/interfaces/InterfaceManager.h"
#include "core/memory/PatternScan.h"
#include "core/cvar/CVar.h"
#include "core/systems/schemas/Schemas.h"
#include "core/features/visuals/chams/Chams.h"
#include "core/features/visuals/chams/Materials.h"
#include "core/features/visuals/esp/Esp.h"
#include "core/features/visuals/glow/Glow.h"
#include "core/features/visuals/skybox/Skybox.h"
#include "core/features/visuals/world/World.h"
#include "core/features/visuals/particles/Particles.h"
#include "core/features/visuals/effects/Effects.h"
#include "core/features/visuals/radar/Radar.h"
#include "core/features/visuals/spotify/Spotify.h"
#include "core/steam/SteamUser.h"
#include "core/features/visuals/removals/Removals.h"
#include "core/features/visuals/bombtimer/BombTimer.h"
#include "core/features/visuals/thirdperson/ThirdPerson.h"
#include "core/features/visuals/crosshair/PenCrosshair.h"
#include "core/features/combat/CombatShared.h"
#include "core/features/combat/Spread.h"
#include "core/features/combat/Accuracy.h"
#include "core/features/combat/Lagcomp.h"
#include "core/features/visuals/grenade/Grenade.h"
#include "core/features/visuals/grenade/GrenadeHelper.h"
#include "core/features/movement/Movement.h"
#include "core/features/movement/MovementExtras.h"
#include "core/features/movement/doli/doli_pipeline.h"
#include "core/features/skins/Skins.h"
#include "core/features/skins/Gloves.h"
#include "core/features/skins/Agents.h"
#include "core/features/skins/SkinPreview.h"
#include "core/features/combat/legit/Legit.h"
#include "render/Renderer.h"
#include <thread>
#include <cstdarg>
#include "LoaderParams.h"

static CRITICAL_SECTION g_logLock;
static bool g_logLockReady = false;
static bool g_consoleEnabled = false;
static HANDLE g_instanceMutex = nullptr;

static HANDLE g_logFile = INVALID_HANDLE_VALUE;
static unsigned long long g_logBytes = 0;
static constexpr unsigned long long kLogFileCap = 4ull * 1024ull * 1024ull;

static void LogInit() {
    InitializeCriticalSection(&g_logLock);
    g_logLockReady = true;

    wchar_t flag[8] = {};
    if (GetEnvironmentVariableW(L"LAVENDER_LOG", flag, 8) == 0 || flag[0] == L'0') return;

    wchar_t dir[MAX_PATH] = {};
    const DWORD n = GetTempPathW(MAX_PATH, dir);
    if (n > 0 && n < MAX_PATH) {
        wchar_t path[MAX_PATH] = {};
        wsprintfW(path, L"%slavender.log", dir);
        g_logFile = CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ,
            nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    }
}

static void LogWrite(const char* text, size_t len) {
    if (!g_logLockReady || !text || len == 0) return;

    EnterCriticalSection(&g_logLock);

    if (g_consoleEnabled) {
        fwrite(text, 1, len, stdout);
        fflush(stdout);
    }

    if (g_logFile != INVALID_HANDLE_VALUE && g_logBytes < kLogFileCap) {
        DWORD written = 0;
        WriteFile(g_logFile, text, static_cast<DWORD>(len), &written, nullptr);
        g_logBytes += written;
    }

    LeaveCriticalSection(&g_logLock);
}

void Log(const char* fmt, ...) {
    if (!g_consoleEnabled && g_logFile == INVALID_HANDLE_VALUE) return;

    char buf[4096];
    va_list args;
    va_start(args, fmt);
    const int len = vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    if (len <= 0) return;
    const size_t used = (static_cast<size_t>(len) < sizeof(buf)) ? static_cast<size_t>(len) : sizeof(buf) - 1;
    LogWrite(buf, used);
}

void LogFile(const char* fmt, ...) {
    if (g_logFile == INVALID_HANDLE_VALUE) return;

    char buf[4096];
    va_list args;
    va_start(args, fmt);
    const int len = vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    if (len <= 0) return;
    const size_t used = (static_cast<size_t>(len) < sizeof(buf)) ? static_cast<size_t>(len) : sizeof(buf) - 1;
    LogWrite(buf, used);
}

static void LogClose() {
    if (!g_logLockReady) return;
    g_logLockReady = false;
    if (g_logFile != INVALID_HANDLE_VALUE) {
        CloseHandle(g_logFile);
        g_logFile = INVALID_HANDLE_VALUE;
    }
    DeleteCriticalSection(&g_logLock);
}

static volatile LONG64 g_sortCallCount = 0;
static uintptr_t g_sortFn = 0;
static uint8_t* g_stub = nullptr;
static uint8_t g_originalBytes[16] = { 0 };

extern "C" void CaptureSortCall(void* array, uint32_t count) {
    InterlockedIncrement64(&g_sortCallCount);
    Chams::OnSortCall(array, count);
}

static void* AllocNear(void* hint, size_t size) {
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    uintptr_t gran = si.dwAllocationGranularity;
    uintptr_t base = (uintptr_t)hint & ~(gran - 1);
    for (int i = 1; i < 0x1000; i++) {
        uintptr_t addr = base - (uintptr_t)i * gran;
        void* mem = VirtualAlloc((void*)addr, size, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
        if (mem) return mem;
    }
    for (int i = 1; i < 0x1000; i++) {
        uintptr_t addr = base + (uintptr_t)i * gran;
        void* mem = VirtualAlloc((void*)addr, size, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
        if (mem) return mem;
    }
    return VirtualAlloc(nullptr, size, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
}

static uint8_t* WriteSortStub(uintptr_t fn) {
    uint8_t* stub = (uint8_t*)AllocNear((void*)fn, 128);
    if (!stub) return nullptr;
    uint8_t* p = stub;

    *p++ = 0x51; *p++ = 0x52;
    *p++ = 0x41; *p++ = 0x50; *p++ = 0x41; *p++ = 0x51;
    *p++ = 0x48; *p++ = 0x83; *p++ = 0xEC; *p++ = 0x28;
    *p++ = 0x4C; *p++ = 0x89; *p++ = 0xC1;
    *p++ = 0x44; *p++ = 0x89; *p++ = 0xCA;
    *p++ = 0x48; *p++ = 0xB8;
    *(uint64_t*)p = (uint64_t)&CaptureSortCall; p += 8;
    *p++ = 0xFF; *p++ = 0xD0;
    *p++ = 0x48; *p++ = 0x83; *p++ = 0xC4; *p++ = 0x28;
    *p++ = 0x41; *p++ = 0x59; *p++ = 0x41; *p++ = 0x58;
    *p++ = 0x5A; *p++ = 0x59;
    *p++ = 0x55; *p++ = 0x56; *p++ = 0x57;
    *p++ = 0x48; *p++ = 0x83; *p++ = 0xEC; *p++ = 0x30;
    *p++ = 0xFF; *p++ = 0x25; *p++ = 0x00; *p++ = 0x00; *p++ = 0x00; *p++ = 0x00;
    *(uint64_t*)p = fn + 16; p += 8;
    return stub;
}

static bool InstallSortHook(uintptr_t fn) {
    memcpy(g_originalBytes, (void*)fn, 16);
    if (g_originalBytes[0] != 0x45 || g_originalBytes[1] != 0x85 || g_originalBytes[2] != 0xC9) return false;
    if (g_originalBytes[3] != 0x0F || g_originalBytes[4] != 0x84) return false;
    if (g_originalBytes[9] != 0x55 || g_originalBytes[10] != 0x56 || g_originalBytes[11] != 0x57) return false;

    g_stub = WriteSortStub(fn);
    if (!g_stub) return false;

    intptr_t rel = (intptr_t)g_stub - (intptr_t)(fn + 9) - 5;
    if (rel < INT32_MIN || rel > INT32_MAX) return false;

    DWORD oldProtect = 0;
    if (!VirtualProtect((void*)(fn + 9), 5, PAGE_EXECUTE_READWRITE, &oldProtect)) return false;
    uint8_t* patch = (uint8_t*)(fn + 9);
    patch[0] = 0xE9;
    *(int32_t*)(patch + 1) = (int32_t)rel;
    VirtualProtect((void*)(fn + 9), 5, oldProtect, &oldProtect);
    FlushInstructionCache(GetCurrentProcess(), (void*)(fn + 9), 5);
    return true;
}

static void RestoreSortHook() {
    if (!g_sortFn) return;
    DWORD oldProtect = 0;
    if (VirtualProtect((void*)(g_sortFn + 9), 5, PAGE_EXECUTE_READWRITE, &oldProtect)) {
        memcpy((void*)(g_sortFn + 9), g_originalBytes + 9, 5);
        VirtualProtect((void*)(g_sortFn + 9), 5, oldProtect, &oldProtect);
        FlushInstructionCache(GetCurrentProcess(), (void*)(g_sortFn + 9), 5);
    }
    if (g_stub) { VirtualFree(g_stub, 0, MEM_RELEASE); g_stub = nullptr; }
}

void MainThread(HMODULE hModule) {
    LogInit();
    Crash::Install();
    FILE* f = nullptr;

    if (g_consoleEnabled) {
        if (!AllocConsole()) { LogClose(); return; }
        freopen_s(&f, "CONOUT$", "w", stdout);
        SetForegroundWindow(GetConsoleWindow());
    }

    LogFile("[Lavender] build %s %s pid=%lu\n", __DATE__, __TIME__,
        static_cast<unsigned long>(GetCurrentProcessId()));
    Log("[Lavender] Initializing...\n");

    if (!OffsetConfig::Load()) {
        Log("[Lavender] Failed to load offsets\n");
        LogClose();
        return;
    }
    OffsetConfig::Resolve();

    ConfigManager::Initialize();

    Spotify::Initialize();
    SteamUser::Initialize();
    Radar::Initialize();

    if (!Materials::Initialize()) Log("[Lavender] Materials failed\n");
    if (!Skybox::Initialize())    Log("[Lavender] Skybox failed\n");
    if (!Skins::Register())       Log("[Lavender] Skins frame stage unavailable\n");
    if (!Gloves::Register())      Log("[Lavender] Gloves frame stage unavailable\n");
    if (!Agents::Register())      Log("[Lavender] Agents frame stage unavailable\n");

    CVar::Initialize();
    systems::schemas::Initialize();
    CombatShared::Initialize();

    if (!Tracing::Initialize()) {
        Log("[Lavender] Tracing failed\n");
    }
    if (!Spread::Initialize()) {
        Log("[Lavender] Spread failed\n");
    }
    if (!Accuracy::Initialize()) {
        Log("[Lavender] Accuracy failed\n");
    }
    Lagcomp::Initialize();

    Removals::Initialize();
    BombTimer::Initialize();

    InputHelper::Initialize();
    CreateMoveHook::Initialize();
    ThirdPerson::Initialize();

    Legit::Initialize();
    Movement::Initialize();
    MovementExtras::Initialize();
    Doli::Initialize();
    PenCrosshair::Initialize();
    Skins::Initialize();
    Gloves::Initialize();
    Agents::Initialize();
    GrenadeHelper::Initialize();

    PresentHook::Initialize();
    std::this_thread::sleep_for(std::chrono::milliseconds(2500));

    const char* pattern = "45 85 C9 0F 84 ? ? ? ? 55 56 57 48 83 EC 30";
    uintptr_t fn = Memory::FindPattern("scenesystem.dll", pattern);
    if (fn) {
        g_sortFn = fn;
        if (InstallSortHook(fn)) Log("[Lavender] Sort hook installed\n");
        else                     Log("[Lavender] Sort hook install FAILED\n");
    }
    else {
        Log("[Lavender] Sort pattern NOT FOUND\n");
    }

    if (Chams::Initialize()) Log("[Lavender] Chams hook installed\n");
    else                     Log("[Lavender] Chams hook install FAILED\n");

    if (Glow::Initialize()) Log("[Lavender] Glow hooks installed\n");
    else                    Log("[Lavender] Glow hooks install FAILED\n");

    if (World::Initialize()) Log("[Lavender] World hooks installed\n");
    else                     Log("[Lavender] World hooks install FAILED\n");

    if (!Particles::Initialize()) Log("[Lavender] Particles unavailable\n");
    GameEvents::Initialize();
    Effects::Initialize();

    Log("[Lavender] Ready.\n");

    while (!Renderer::ShouldUnload()) {
        if (GetAsyncKeyState(Renderer::GetUnloadKey()) & 1) Renderer::RequestUnload();
        std::this_thread::sleep_for(std::chrono::milliseconds(16));
    }

    Legit::Shutdown();
    Movement::Shutdown();
    MovementExtras::Shutdown();
    Doli::Shutdown();
    PenCrosshair::Shutdown();
    Grenade::Shutdown();
    GrenadeHelper::Shutdown();
    ThirdPerson::Shutdown();
    Effects::Shutdown();
    GameEvents::Shutdown();
    Radar::Shutdown();
    Spotify::Shutdown();
    SteamUser::Shutdown();
    CreateMoveHook::Shutdown();
    InputHelper::Shutdown();
    BombTimer::Shutdown();
    Removals::Shutdown();
    RestoreSortHook();
    Chams::Shutdown();
    Glow::Shutdown();
    World::Shutdown();
    Particles::Shutdown();
    Lagcomp::Shutdown();
    Spread::Shutdown();
    Accuracy::Shutdown();
    Tracing::Shutdown();
    CombatShared::Shutdown();
    systems::schemas::Shutdown();
    CVar::Shutdown();
    Esp::Shutdown();
    Skybox::Shutdown();
    Materials::Shutdown();
    ConfigManager::Shutdown();
    SkinPreview::Shutdown();
    PresentHook::Shutdown();
    Crash::Shutdown();
    if (f) fclose(f);
    LogClose();
    if (g_consoleEnabled) FreeConsole();
    FreeLibraryAndExitThread(hModule, 0);
}

BOOL WINAPI DllMain(HMODULE hModule, DWORD ul_reason_for_call, LPVOID lpReserved) {
    if (ul_reason_for_call == DLL_PROCESS_ATTACH) {
        const auto* params = (const Lavender::LoaderParams*)lpReserved;
        if (params == nullptr ||
            params->magic != Lavender::kLoaderMagic ||
            params->version != Lavender::kLoaderVersion) {
            return FALSE;
        }

        wchar_t guardName[64] = {};
        wsprintfW(guardName, L"Local\\LavenderInjected_%lu",
            static_cast<unsigned long>(GetCurrentProcessId()));
        HANDLE guard = CreateMutexW(nullptr, FALSE, guardName);
        if (guard && GetLastError() == ERROR_ALREADY_EXISTS) {
            CloseHandle(guard);
            return FALSE;
        }
        g_instanceMutex = guard;

        g_consoleEnabled = (params->flags & Lavender::LoaderFlagDebugConsole) != 0;

        DisableThreadLibraryCalls(hModule);
        std::thread(MainThread, hModule).detach();
    }
    else if (ul_reason_for_call == DLL_PROCESS_DETACH) {
        if (g_instanceMutex) {
            CloseHandle(g_instanceMutex);
            g_instanceMutex = nullptr;
        }
    }
    return TRUE;
}