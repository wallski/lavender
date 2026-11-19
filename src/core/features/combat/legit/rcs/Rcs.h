#pragma once

namespace Rcs {

    bool Initialize();
    void Shutdown();

    bool IsEnabled();
    void SetEnabled(bool enabled);

    float GetPitch();
    void  SetPitch(float percent);

    float GetYaw();
    void  SetYaw(float percent);

    int  GetStartBullet();
    void SetStartBullet(int bullet);

    float GetDampening();
    void  SetDampening(float percent);

    bool GetPunch(float& pitch, float& yaw);

    bool IsSuppressed();
    void SetSuppressed(bool suppressed);
}
