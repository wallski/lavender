#pragma once
#include <cstdint>

namespace GloveCatalog {

    struct Kit {
        int          id;
        const char*  name;
        std::uint8_t rarity;
    };

    struct Glove {
        int          defIndex;
        const char*  name;
        const char*  model;
        const char*  preview;
        int          firstKit;
        int          kitCount;
        std::uint8_t team;
    };

    int           Count();
    const Glove&  At(int index);
    int           Find(int defIndex);

    int           KitCount(int gloveIndex);
    const Kit&    KitAt(int gloveIndex, int kitIndex);
    int           FindKit(int gloveIndex, int paintKit);

    const char*   Name(int defIndex);
}
