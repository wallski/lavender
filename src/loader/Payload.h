#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace Payload {

    bool Load(std::vector<uint8_t>& out, std::string& error);

}