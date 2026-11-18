#pragma once
#include <cstdint>

namespace Skins {

    struct Entry {
        int   kit;
        float wear;
        int   seed;
        int   statTrak;
        int   model;
    };

    constexpr int kTeamT = 2;
    constexpr int kTeamCT = 3;

    void Initialize();
    void Shutdown();
    bool Register();

    bool IsEnabled();
    void SetEnabled(bool enabled);

    Entry       GetEntry(int weaponIndex, int team);
    void        SetKit(int weaponIndex, int team, int paintKit);
    void        SetWear(int weaponIndex, int team, float wear);
    void        SetSeed(int weaponIndex, int team, int seed);
    void        SetStatTrak(int weaponIndex, int team, int value);
    void        SetModel(int weaponIndex, int team, int defIndex);
    void        ResetEntry(int weaponIndex, int team);
    void        ResetEntry(int weaponIndex);

    int         IndexForDefIndex(int defIndex);

    bool        GetWeaponListLayout(int* ptrOffset, int* sizeOffset);
}