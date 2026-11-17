#pragma once
#include <cstdint>

namespace Particles {

    bool Initialize();
    void Shutdown();

    bool IsReady();
    uintptr_t Manager();

    bool Precache(const char* path);
    int  Create(const char* path);
    void ResetCache();
    bool Exists(int effect);
    bool SetControlPoint(int effect, int controlPoint, const float value[3]);
    bool SetEntityBinding(int effect, int controlPoint, uintptr_t entity);
    void Destroy(int effect);
}