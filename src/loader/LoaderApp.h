#pragma once
#include <Windows.h>

namespace LoaderApp {

    HWND Window();

    void RequestMinimize();

    void RequestClose();

    void HideToBackground();

    void RestoreWindow();

    bool IsHidden();

    bool IsAlwaysOnTop();

    void SetAlwaysOnTop(bool on);

}
