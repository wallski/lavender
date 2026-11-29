#include "pch.h"
#include "loader/Flow.h"
#include "loader/Settings.h"
#include "loader/Payload.h"
#include "loader/Injector.h"
#include "LoaderParams.h"

#include <tlhelp32.h>
#include <shellapi.h>
#include <atomic>
#include <mutex>

#pragma comment(lib, "shell32.lib")

namespace Flow {

namespace {

    enum class Stage {
        Idle,
        LocatingSteam,
        StartingSteam,
        WaitingSteam,
        LocatingCs2,
        StartingCs2,
        WaitingCs2,
        Injecting,
        Done,
        Failed
    };

    std::thread g_worker;
    std::atomic<bool> g_cancel{ false };
    std::atomic<bool> g_busy{ false };
    std::atomic<bool> g_injectedEvent{ false };
    uint32_t g_injectedPid = 0;

    std::mutex g_textLock;
    std::string g_status = "Ready";
    std::string g_hint = "Ready to inject";

    bool g_console = false;

    constexpr const wchar_t* kSteamExe = L"steam.exe";
    constexpr const wchar_t* kCs2Exe = L"cs2.exe";
    constexpr const char* kCs2Url = "steam://rungameid/730";
    constexpr const char* kSteamUrl = "steam://open/main";

    void SetText(const char* status, const char* hint) {
        std::lock_guard<std::mutex> lock(g_textLock);
        g_status = status;
        g_hint = hint;
    }

    uint32_t FindProcess(const wchar_t* exe) {
        const HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if (snap == INVALID_HANDLE_VALUE) return 0;

        PROCESSENTRY32W entry{};
        entry.dwSize = sizeof(entry);

        uint32_t pid = 0;
        if (Process32FirstW(snap, &entry)) {
            do {
                if (_wcsicmp(entry.szExeFile, exe) == 0) {
                    pid = entry.th32ProcessID;
                    break;
                }
            } while (Process32NextW(snap, &entry));
        }

        CloseHandle(snap);
        return pid;
    }

    bool HasModule(uint32_t pid, const wchar_t* name) {
        const HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid);
        if (snap == INVALID_HANDLE_VALUE) return false;

        MODULEENTRY32W entry{};
        entry.dwSize = sizeof(entry);

        bool found = false;
        if (Module32FirstW(snap, &entry)) {
            do {
                if (_wcsicmp(entry.szModule, name) == 0) {
                    found = true;
                    break;
                }
            } while (Module32NextW(snap, &entry));
        }

        CloseHandle(snap);
        return found;
    }

    struct WindowSearch {
        uint32_t pid;
        HWND found;
    };

    BOOL CALLBACK FindWindowProc(HWND hwnd, LPARAM param) {
        auto* search = (WindowSearch*)param;

        DWORD pid = 0;
        GetWindowThreadProcessId(hwnd, &pid);
        if (pid != search->pid) return TRUE;
        if (!IsWindowVisible(hwnd)) return TRUE;
        if (GetWindow(hwnd, GW_OWNER) != nullptr) return TRUE;
        if (GetWindowTextLengthW(hwnd) == 0) return TRUE;

        search->found = hwnd;
        return FALSE;
    }

    HWND FindGameWindow(uint32_t pid) {
        WindowSearch search{ pid, nullptr };
        EnumWindows(&FindWindowProc, (LPARAM)&search);
        return search.found;
    }

    bool ShellOpen(const char* url, std::string& error) {
        const HINSTANCE result = ShellExecuteA(nullptr, "open", url, nullptr, nullptr, SW_SHOWNORMAL);
        if ((INT_PTR)result <= 32) {
            error = "Cannot open " + std::string(url);
            return false;
        }
        return true;
    }

    bool SleepCancellable(DWORD ms) {
        const DWORD step = 50;
        for (DWORD waited = 0; waited < ms; waited += step) {
            if (g_cancel) return false;
            Sleep(step);
        }
        return !g_cancel;
    }

    void Fail(const std::string& message) {
        SetText("Failed", message.c_str());
        g_busy = false;
    }

    void Worker() {
        SetText("Locating Steam", "Checking whether Steam is running");

        uint32_t steamPid = FindProcess(kSteamExe);
        if (g_cancel) {
            SetText("Ready", "Ready to inject");
            g_busy = false;
            return;
        }

        if (steamPid == 0) {
            SetText("Starting Steam", "Opening the Steam client");

            std::string launchError;
            if (!ShellOpen(kSteamUrl, launchError)) {
                Fail(launchError);
                return;
            }

            SetText("Waiting for Steam", "Finish signing in and the game will start");
            while (!g_cancel && FindProcess(kSteamExe) == 0) {
                if (!SleepCancellable(500)) break;
            }
            if (g_cancel) {
                SetText("Ready", "Ready to inject");
                g_busy = false;
                return;
            }
        }

        SetText("Locating CS2", "Checking whether the game is running");

        uint32_t cs2Pid = FindProcess(kCs2Exe);
        if (g_cancel) {
            SetText("Ready", "Ready to inject");
            g_busy = false;
            return;
        }

        if (cs2Pid == 0) {
            SetText("Starting CS2", "Asking Steam to run Counter-Strike 2");

            std::string launchError;
            if (!ShellOpen(kCs2Url, launchError)) {
                Fail(launchError);
                return;
            }

            while (!g_cancel && (cs2Pid = FindProcess(kCs2Exe)) == 0) {
                SetText("Waiting for CS2", "Loading the game, this can take a moment");
                if (!SleepCancellable(500)) break;
            }
            if (g_cancel) {
                SetText("Ready", "Ready to inject");
                g_busy = false;
                return;
            }
        }

        if (g_injectedPid != 0 && g_injectedPid == cs2Pid) {
            SetText("Injected", "Lavender is already running in the game");
            g_busy = false;
            return;
        }

        while (!g_cancel && FindGameWindow(cs2Pid) == nullptr) {
            SetText("Waiting for CS2", "Waiting for the game window");
            if (!SleepCancellable(500)) break;
        }
        if (g_cancel) {
            SetText("Ready", "Ready to inject");
            g_busy = false;
            return;
        }

        while (!g_cancel && !HasModule(cs2Pid, L"client.dll")) {
            SetText("Waiting for CS2", "Waiting for the game client");
            if (!SleepCancellable(500)) break;
        }
        if (g_cancel) {
            SetText("Ready", "Ready to inject");
            g_busy = false;
            return;
        }

        SetText("Waiting for CS2", "Letting the game finish loading");
        if (!SleepCancellable(2000)) {
            SetText("Ready", "Ready to inject");
            g_busy = false;
            return;
        }

        {
            wchar_t guardName[64] = {};
            wsprintfW(guardName, L"Local\\LavenderInjected_%lu",
                static_cast<unsigned long>(cs2Pid));
            HANDLE guard = OpenMutexW(SYNCHRONIZE, FALSE, guardName);
            if (guard) {
                CloseHandle(guard);
                SetText("Injected", "Lavender is already running in the game");
                g_busy = false;
                return;
            }
        }

        SetText("Injecting", "Mapping the module into the game");

        std::vector<uint8_t> image;
        std::string loadError;
        if (!Payload::Load(image, loadError)) {
            Fail(loadError);
            return;
        }

        Lavender::LoaderParams params{};
        params.magic = Lavender::kLoaderMagic;
        params.version = Lavender::kLoaderVersion;
        params.flags = g_console ? Lavender::LoaderFlagDebugConsole : Lavender::LoaderFlagNone;

        const Injector::Result result =
            Injector::MapIntoProcess(cs2Pid, image, &params, sizeof(params));

        if (!result.ok) {
            Fail(result.error);
            return;
        }

        SetText("Injected", "Lavender is running in the game");
        g_injectedPid = cs2Pid;
        g_injectedEvent = true;
        g_busy = false;
    }

}

void Initialize() {
    g_console = Settings::GetBool("console", false);
}

void Shutdown() {
    Cancel();
    if (g_worker.joinable()) g_worker.join();
}

void Start() {
    if (g_busy) return;
    if (g_worker.joinable()) g_worker.join();

    g_cancel = false;
    g_busy = true;
    SetText("Starting", "Preparing to inject");

    g_worker = std::thread(Worker);
}

void Cancel() {
    g_cancel = true;
}

bool Busy() {
    return g_busy;
}

std::string Status() {
    std::lock_guard<std::mutex> lock(g_textLock);
    return g_status;
}

std::string Hint() {
    std::lock_guard<std::mutex> lock(g_textLock);
    return g_hint;
}

bool ConsoleEnabled() {
    return g_console;
}

void SetConsoleEnabled(bool value) {
    g_console = value;
    Settings::SetBool("console", value);
    Settings::Save();
}

bool TakeInjectedEvent() {
    return g_injectedEvent.exchange(false);
}

}
