#pragma once
#include <string>

namespace Auth {

    enum class State { SignedOut, SigningIn, SignedIn, Failed };

    void Initialize();
    void Shutdown();

    State GetState();
    std::string Message();
    std::string LicenseKey();

    char* KeyBuffer();
    size_t KeyBufferSize();
    bool* RememberPtr();

    void SignIn();
    void SignOut();

}
