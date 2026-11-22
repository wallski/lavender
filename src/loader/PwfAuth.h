#pragma once
#include <string>

namespace PwfAuth {

    struct LoginResult {
        bool ok = false;
        std::string error;
        std::string sessionId;
        std::string licenseKey;
        std::string message;
        int heartbeatInterval = 30;
    };

    struct HeartbeatResult {
        bool ok = false;
        bool revoked = false;
        std::string code;
        std::string message;
    };

    LoginResult Login(const std::string& licenseKey);

    HeartbeatResult Heartbeat(const std::string& sessionId, const std::string& licenseKey);

    void Logout(const std::string& sessionId, const std::string& licenseKey);

    std::string HardwareId();

}
