#pragma once
#include <cstdint>

namespace GrenadeHelper {

    enum class Type : int {
        Smoke = 0,
        Molotov = 1,
        Frag = 2,
        Flash = 3,
    };

    void Initialize();
    void Shutdown();

    void Render();

    void DrawMenu();

    void DrawTrajectoryCard();

    void DrawPopups();

    bool IsEnabled();
    void SetEnabled(bool enabled);

    bool IsVisible();
    void SetVisible(bool enabled);

    float GetCircleRadius();
    void  SetCircleRadius(float radius);

    float GetCircleThickness();
    void  SetCircleThickness(float thickness);

    float GetTextSize();
    void  SetTextSize(float size);

    bool GetFilter(int type);
    void SetFilter(int type, bool enabled);

    float* GetCircleColor();
    void   SetCircleColor(const float color[4]);

    float* GetActiveColor();
    void   SetActiveColor(const float color[4]);

    float* GetLineColor();
    void   SetLineColor(const float color[4]);

    float* GetTextColor();
    void   SetTextColor(const float color[4]);

    int  GetAddKey();
    void SetAddKey(int key);

    int  GetDeleteKey();
    void SetDeleteKey(int key);

    const char* GetMapName();
}