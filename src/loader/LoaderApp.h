#pragma once
#include <Windows.h>

namespace LoaderApp {

    HWND Window();

    void RequestMinimize();

    void RequestClose();

    bool IsAlwaysOnTop();

    void SetAlwaysOnTop(bool on);

}
