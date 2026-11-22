#pragma once
#include <cstdint>

struct UsercmdLayout;

namespace Legit {

    enum Group : int {
        Pistol = 0,
        Smg,
        Rifle,
        Shotgun,
        Sniper,
        Lmg,
        Count
    };

    enum BindMode : int {
        BindHold = 0,
        BindToggle = 1,
        BindAlways = 2
    };

    enum Priority : int {
        PriorityCrosshair = 0,
        PriorityLowestHp = 1,
        PriorityDistance = 2,
        PriorityCount = 3
    };

    // Hit-box bits shared by the aimbot and the triggerbot.
    enum HitboxBits : int {
        HbHead = 1 << 0,
        HbNeck = 1 << 1,
        HbChest = 1 << 2,
        HbStomach = 1 << 3,
        HbPelvis = 1 << 4,
    };

    struct GroupSettings {
        // aimbot
        bool  aimbot = false;
        int   aimbotKey = VK_XBUTTON2;
        int   aimbotMode = BindHold;
        float fov = 5.0f;
        int   smooth = 5;
        int   hitboxMask = HbHead;          // aimbot hit-boxes
        bool  teamCheck = true;
        bool  humanize = true;
        float humanizeAmount = 0.10f;
        bool  multipoint = true;
        float multipointScale = 35.0f;
        int   priority = PriorityCrosshair;

        // When ON the aimbot only considers targets it can see; when OFF it ignores
        // walls completely and locks onto players regardless of obstruction.
        // Independent of the autowall / penetration settings.
        bool  visibleOnly = true;

        // triggerbot
        bool  triggerbot = false;
        int   triggerKey = VK_XBUTTON1;
        int   triggerMode = BindHold;
        int   triggerDelay = 5;
        int   triggerHitchance = 80;
        bool  triggerHeadOnly = false;
        bool  seedMode = false;
        bool  autowall = true;
        int   minDamage = 25;

        // Silent aim: shots snap to the best target inside silentFov while the
        // camera stays where the player is looking.
        bool  silentAim = false;
        float silentFov = 5.0f;

        // Fire automatically when silent aim has a target (no triggerbot needed).
        // Uses triggerDelay for the reaction time.
        bool  autoShoot = false;
    };

    bool Initialize();
    void Shutdown();

    bool IsEnabled();
    void SetEnabled(bool enabled);

    GroupSettings* GetGroup(int group);
    const char* GroupName(int group);
    int  GroupForWeaponType(int type);

    // FOV of the currently-held weapon group (for the on-screen FOV circle).
    float GetActiveFov();

    // Aim + trigger target detection run on the render thread.
    void Tick();

    // Number of hit-box bits used by the config/menu.
    constexpr int kHitboxCount = 5;
}
