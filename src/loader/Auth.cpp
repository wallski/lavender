#include "pch.h"
#include "loader/Auth.h"
#include "loader/PwfAuth.h"
#include "loader/Settings.h"

#include <atomic>
#include <mutex>
#include <cstring>

namespace Auth {

namespace {

    constexpr size_t kKeyBufSize = 128;

    std::atomic<int> g_state{ (int)State::SignedOut };
    std::mutex g_mtx;
    std::string g_message;
    std::string g_licenseKey;
    std::string g_session;
    int g_hbInterval = 30;

    std::thread g_loginThread;
    std::thread g_hbThread;
    std::atomic<bool> g_hbRun{ false };
    std::atomic<uint64_t> g_generation{ 0 };

    char g_keyBuf[kKeyBufSize] = { 0 };
    bool g_remember = true;

    std::string GetKey() {
        std::lock_guard<std::mutex> l(g_mtx);
        return g_licenseKey;
    }

    void SetMessage(const std::string& m) {
        std::lock_guard<std::mutex> l(g_mtx);
        g_message = m;
    }

    void SaveCredential(const std::string& key, bool remember) {
        if (remember) {
            Settings::Set("license_key", Settings::Obfuscate(key));
            Settings::SetBool("remember", true);
        } else {
            Settings::Set("license_key", "");
            Settings::SetBool("remember", false);
        }
        Settings::Save();
    }

    void StartHeartbeat(const std::string& session, const std::string& key, int interval) {
        if (g_hbThread.joinable()) g_hbThread.detach();

        const uint64_t gen = g_generation.load();
        g_hbRun = true;

        g_hbThread = std::thread([session, key, interval, gen]() {
            int elapsed = 0;
            while (g_hbRun.load() && g_generation.load() == gen) {
                for (int i = 0; i < 10; ++i) {
                    if (!g_hbRun.load() || g_generation.load() != gen) return;
                    std::this_thread::sleep_for(std::chrono::milliseconds(100));
                }

                if (++elapsed < interval) continue;
                elapsed = 0;

                const PwfAuth::HeartbeatResult r = PwfAuth::Heartbeat(session, key);
                if (g_generation.load() != gen) return;

                if (r.revoked) {
                    SetMessage(r.message.empty()
                        ? ("Session ended (" + r.code + ")")
                        : r.message);
                    g_hbRun = false;
                    g_state = (int)State::SignedOut;
                    return;
                }
            }
        });
    }

}

State GetState() { return (State)g_state.load(); }

std::string Message() {
    std::lock_guard<std::mutex> l(g_mtx);
    return g_message;
}

std::string LicenseKey() { return GetKey(); }

char* KeyBuffer() { return g_keyBuf; }
size_t KeyBufferSize() { return kKeyBufSize; }
bool* RememberPtr() { return &g_remember; }

void Initialize() {
    Settings::Initialize();

    const std::string key = Settings::Get("license_key");
    g_remember = Settings::GetBool("remember", true);

    if (g_remember && !key.empty()) {
        const std::string plain = Settings::Deobfuscate(key);
        if (!plain.empty() && plain.size() < kKeyBufSize)
            strcpy_s(g_keyBuf, plain.c_str());
        if (!plain.empty())
            SignIn();
    }
}

void SignIn() {
    if (g_state.load() == (int)State::SigningIn) return;

    const std::string key = g_keyBuf;
    if (key.empty()) {
        SetMessage("Enter your license key");
        g_state = (int)State::Failed;
        return;
    }

    const bool remember = g_remember;

    if (g_loginThread.joinable()) g_loginThread.detach();
    g_hbRun = false;
    const uint64_t gen = ++g_generation;

    g_state = (int)State::SigningIn;
    SetMessage("");

    g_loginThread = std::thread([key, remember, gen]() {
        const PwfAuth::LoginResult r = PwfAuth::Login(key);
        if (g_generation.load() != gen) return;
        if (r.ok) {
            {
                std::lock_guard<std::mutex> l(g_mtx);
                g_licenseKey = key;
                g_session = r.sessionId;
                g_hbInterval = r.heartbeatInterval > 0 ? r.heartbeatInterval : 30;
                g_message.clear();
            }
            SaveCredential(key, remember);
            g_state = (int)State::SignedIn;
            StartHeartbeat(r.sessionId, key, r.heartbeatInterval > 0 ? r.heartbeatInterval : 30);
        } else {
            SetMessage(r.error.empty() ? "Sign-in failed" : r.error);
            g_state = (int)State::Failed;
        }
    });
}

void SignOut() {
    g_hbRun = false;
    ++g_generation;

    if (g_hbThread.joinable()) g_hbThread.detach();
    if (g_loginThread.joinable()) g_loginThread.detach();

    std::string session, key;
    {
        std::lock_guard<std::mutex> l(g_mtx);
        session = g_session;
        key = g_licenseKey;
        g_session.clear();
        g_licenseKey.clear();
        g_message.clear();
    }

    g_state = (int)State::SignedOut;
    SaveCredential("", false);

    if (!session.empty() || !key.empty())
        std::thread([session, key]() { PwfAuth::Logout(session, key); }).detach();
}

void Shutdown() {
    g_hbRun = false;
    ++g_generation;
    if (g_hbThread.joinable()) g_hbThread.join();
    if (g_loginThread.joinable()) g_loginThread.join();
}

}
