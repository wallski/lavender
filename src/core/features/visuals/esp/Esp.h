#pragma once
#include <cstdint>

namespace Esp {

    void Render();
    void Shutdown();

    bool IsEnabled();
    void SetEnabled(bool enabled);

    bool IsTeamCheck();
    void SetTeamCheck(bool enabled);

    bool IsBoxEnabled();
    void SetBoxEnabled(bool enabled);

    int  GetBoxStyle();
    void SetBoxStyle(int style);

    bool IsBoxFillEnabled();
    void SetBoxFillEnabled(bool enabled);

    bool IsBoxOutlineEnabled();
    void SetBoxOutlineEnabled(bool enabled);

    float GetBoxCornerLength();
    void SetBoxCornerLength(float length);

    float* GetBoxVisibleColor();
    float* GetBoxOccludedColor();
    float* GetBoxFillColor();
    void SetBoxVisibleColor(const float color[4]);
    void SetBoxOccludedColor(const float color[4]);
    void SetBoxFillColor(const float color[4]);

    bool IsHealthEnabled();
    void SetHealthEnabled(bool enabled);

    int  GetHealthPosition();
    void SetHealthPosition(int position);

    int  GetHealthStyle();
    void SetHealthStyle(int style);

    float* GetHealthColor();
    float* GetHealthLowColor();
    float* GetHealthHighColor();
    void SetHealthColor(const float color[4]);
    void SetHealthLowColor(const float color[4]);
    void SetHealthHighColor(const float color[4]);

    bool IsHealthShowValue();
    void SetHealthShowValue(bool enabled);

    float GetHealthThickness();
    void SetHealthThickness(float thickness);

    bool IsAmmoEnabled();
    void SetAmmoEnabled(bool enabled);

    int  GetAmmoPosition();
    void SetAmmoPosition(int position);

    float* GetAmmoColor();
    void SetAmmoColor(const float color[4]);

    bool IsAmmoShowValue();
    void SetAmmoShowValue(bool enabled);

    float GetAmmoThickness();
    void SetAmmoThickness(float thickness);

    bool IsNameEnabled();
    void SetNameEnabled(bool enabled);

    int  GetNamePosition();
    void SetNamePosition(int position);

    float* GetNameColor();
    float* GetNameOccludedColor();
    void SetNameColor(const float color[4]);
    void SetNameOccludedColor(const float color[4]);

    bool IsSkeletonEnabled();
    void SetSkeletonEnabled(bool enabled);

    float* GetSkeletonColor();
    float* GetSkeletonOccludedColor();
    void SetSkeletonColor(const float color[4]);
    void SetSkeletonOccludedColor(const float color[4]);

    float GetSkeletonThickness();
    void SetSkeletonThickness(float thickness);

    bool IsSkeletonDebug();
    void SetSkeletonDebug(bool enabled);

    bool IsFovCircleEnabled();
    void SetFovCircleEnabled(bool enabled);

    float* GetFovCircleColor();
    void SetFovCircleColor(const float color[4]);

    bool IsWeaponEnabled();
    void SetWeaponEnabled(bool enabled);

    int  GetWeaponIconMode();
    void SetWeaponIconMode(int mode);

    float* GetWeaponColor();
    float* GetWeaponOccludedColor();
    void SetWeaponColor(const float color[4]);
    void SetWeaponOccludedColor(const float color[4]);

    bool IsFlagsEnabled();
    void SetFlagsEnabled(bool enabled);

    uint32_t GetFlags();
    void SetFlags(uint32_t flags);
    bool GetFlag(int index);
    void SetFlag(int index, bool enabled);

    bool IsOofEnabled();
    void SetOofEnabled(bool enabled);

    float GetOofRadiusX();
    void SetOofRadiusX(float radius);
    float GetOofRadiusY();
    void SetOofRadiusY(float radius);
    float GetOofWidth();
    void SetOofWidth(float width);
    float GetOofHeight();
    void SetOofHeight(float height);

    float* GetOofVisibleColor();
    float* GetOofOccludedColor();
    void SetOofVisibleColor(const float color[4]);
    void SetOofOccludedColor(const float color[4]);

    bool IsItemOverlayEnabled();
    void SetItemOverlayEnabled(bool enabled);

    bool IsItemOverlayText();
    void SetItemOverlayText(bool enabled);

    bool IsItemOverlayDistance();
    void SetItemOverlayDistance(bool enabled);

    float GetItemOverlayMaxDistance();
    void SetItemOverlayMaxDistance(float distance);

    float* GetItemOverlayColor();
    void SetItemOverlayColor(const float color[4]);

    bool IsSpectatorListEnabled();
    void SetSpectatorListEnabled(bool enabled);

    float* GetSpectatorListColor();
    void SetSpectatorListColor(const float color[4]);

    float* GetSpectatorListPosition();
    void SetSpectatorListPosition(const float position[2]);
}