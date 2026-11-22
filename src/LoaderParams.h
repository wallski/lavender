#pragma once

#include <cstdint>

namespace Lavender {

    constexpr uint32_t kLoaderMagic = 0x5244564Cu;
    constexpr uint32_t kLoaderVersion = 1;

    enum LoaderFlags : uint32_t {
        LoaderFlagNone = 0,
        LoaderFlagDebugConsole = 1u << 0,
    };

    struct LoaderParams {
        uint32_t magic;
        uint32_t version;
        uint32_t flags;
        uint32_t reserved;
    };

}