#pragma once
#include <cstdint>

namespace Particles {

    bool Initialize();
    void Shutdown();

    bool IsReady();
    uintptr_t Manager();

    int  Create(const char* path);
    bool SetControlPoint(int effect, int controlPoint, const float value[3]);
    void Destroy(int effect);
}