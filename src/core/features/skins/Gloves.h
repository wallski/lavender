#pragma once
#include <cstdint>

namespace Gloves {

    struct Entry {
        int   model;
        int   kit;
        float wear;
        int   seed;
    };

    constexpr int kTeamT = 2;
    constexpr int kTeamCT = 3;

    void Initialize();
    void Shutdown();
    bool Register();

    bool IsEnabled();
    void SetEnabled(bool enabled);

    Entry GetEntry(int team);
    void  SetModel(int team, int defIndex);
    void  SetKit(int team, int paintKit);
    void  SetWear(int team, float wear);
    void  SetSeed(int team, int seed);
    void  ResetEntry(int team);
}
