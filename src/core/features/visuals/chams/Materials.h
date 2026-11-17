#pragma once
#include <cstdint>

namespace Materials {

    enum class Id : int {
        None = 0,
        Matte,
        Flat,
        Glow,
        Outlines,
        Bloom,
        MatteIgnoreZ,
        FlatIgnoreZ,
        GlowIgnoreZ,
        OutlinesIgnoreZ,
        BloomIgnoreZ,
        Liquid,
        Metallic,
        Electric,
        Distortion,
        Hologram,
        Pearl,
        LiquidIgnoreZ,
        DistortionIgnoreZ,
        HologramIgnoreZ,
        MetallicIgnoreZ,
        ElectricIgnoreZ,
        PearlIgnoreZ,
        Count
    };

    bool Initialize();
    void Shutdown();
    void Reinitialize();
    void Reset();

    uintptr_t Compile(const char* kv, const char* name);

    uintptr_t Get(Id id);
    const char* GetName(Id id);
    int GetCount();

    Id IgnoreZ(Id id);
    bool HasIgnoreZ(Id id);
}