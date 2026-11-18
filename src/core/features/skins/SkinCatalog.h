#pragma once
#include <cstdint>

namespace SkinCatalog {

    struct Kit {
        int         id;
        const char* name;
        bool        legacy;
        std::uint8_t rarity;
    };

    struct Weapon {
        int         defIndex;
        const char* name;
        int         firstKit;
        int         kitCount;
        std::uint8_t team;
    };

    int           WeaponCount();
    const Weapon& WeaponAt(int index);
    int           FindWeapon(int defIndex);

    int           KitCount(int weaponIndex);
    const Kit&    KitAt(int weaponIndex, int kitIndex);
    int           FindKit(int weaponIndex, int paintKit);

    const char*   WeaponName(int defIndex);
}
