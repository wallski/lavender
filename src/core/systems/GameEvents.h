#pragma once
#include <cstdint>

namespace GameEvents {

    using Handler = void(__fastcall*)(void* event);

    bool Initialize();
    void Shutdown();
    bool IsReady();

    bool Add(const char* name, Handler handler);

    uintptr_t GetController(uintptr_t event, const char* key);
    uintptr_t GetPawn(uintptr_t event, const char* key);
    int       GetInt(uintptr_t event, const char* key, int defaultValue);
}
