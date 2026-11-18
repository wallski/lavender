#pragma once
#include <cstdint>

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

    const char* CurrentName(int team);
}
