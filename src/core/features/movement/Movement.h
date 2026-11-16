#pragma once
#include <cstdint>

namespace Movement {

    void Initialize();
    void Shutdown();

    void Render();

    bool IsBhop();
    void SetBhop(bool enabled);

    bool IsAutoStrafe();
    void SetAutoStrafe(bool enabled);

    bool IsAirStrafe();
    void SetAirStrafe(bool enabled);

    enum class PeekMode : int {
        Toggle = 0,
        Hold = 1,
    };

    bool IsQuickPeek();
    void SetQuickPeek(bool enabled);

    int  GetQuickPeekMode();
    void SetQuickPeekMode(int mode);

    int  GetQuickPeekKey();
    void SetQuickPeekKey(int vk);

    float* GetQuickPeekColor();
    void   SetQuickPeekColor(const float color[4]);
}