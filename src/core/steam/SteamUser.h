#pragma once

namespace SteamUser {

    void Initialize();
    void Shutdown();
    void Update();

    const char* PersonaName();
    void* AvatarTexture();
    bool HasAvatar();
}
