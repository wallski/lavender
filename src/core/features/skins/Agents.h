#pragma once
#include <cstdint>
#include <cstddef>

namespace Agents {

    constexpr int kTeamT = 2;
    constexpr int kTeamCT = 3;

    void Initialize();
    void Shutdown();
    bool Register();

    bool IsEnabled();
    void SetEnabled(bool enabled);

    int  GetDef(int team);
    void SetDef(int team, int defIndex);

    void SetCustomModel(int team, const char* path);
    bool GetCustomModel(int team, char* out, size_t capacity);

    const char* CurrentName(int team);
}
