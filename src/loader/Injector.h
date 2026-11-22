#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace Injector {

    struct Result {
        bool ok = false;
        std::string error;
        uintptr_t base = 0;
    };

    Result MapIntoProcess(uint32_t pid, const std::vector<uint8_t>& image,
        const void* params = nullptr, size_t paramsSize = 0);

}