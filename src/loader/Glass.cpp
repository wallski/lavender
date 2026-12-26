#include "pch.h"
#include "loader/Glass.h"
#include <dwmapi.h>

#pragma comment(lib, "dwmapi.lib")

#ifndef DWMWA_WINDOW_CORNER_PREFERENCE
#define DWMWA_WINDOW_CORNER_PREFERENCE 33
#endif
#ifndef DWMWCP_ROUND
#define DWMWCP_ROUND 2
#endif

namespace Glass {

    void ApplyShape(HWND hwnd, int radius) {
        if (!hwnd) return;

        const int pref = DWMWCP_ROUND;
        if (SUCCEEDED(DwmSetWindowAttribute(hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &pref, sizeof(pref)))) {
            SetWindowRgn(hwnd, nullptr, TRUE);
            return;
        }

        RECT rect{};
        if (!GetWindowRect(hwnd, &rect)) return;

        const int w = rect.right - rect.left;
        const int h = rect.bottom - rect.top;
        if (w <= 0 || h <= 0) return;

        HRGN rgn = CreateRoundRectRgn(0, 0, w + 1, h + 1, radius * 2, radius * 2);
        if (!rgn) return;

        SetWindowRgn(hwnd, rgn, TRUE);
    }

}
