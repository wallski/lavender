#pragma once
#include <cstdint>

namespace AgentCatalog {

    struct Agent {
        int          defIndex;
        int          team;
        const char*  name;
        const char*  model;
        const char*  preview;
        std::uint8_t rarity;
    };

    int           Count();
    const Agent&  At(int index);
    int           Find(int defIndex);
    const char*   Name(int defIndex);
}
