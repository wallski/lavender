#pragma once
#include <cstdint>

namespace Radar {

    bool Initialize();
    void Shutdown();

    bool IsEnabled();
    void SetEnabled(bool enabled);
}