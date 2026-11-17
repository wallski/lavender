#pragma once
#include <cstdint>

namespace Particles {

    bool Initialize();
    void Shutdown();

    bool IsReady();
    uintptr_t Manager();

    bool Precache(const char* path);
    int  Create(const char* path);
    bool Exists(int effect);
    bool SetControlPoint(int effect, int controlPoint, const float value[3]);
    void Destroy(int effect);
}