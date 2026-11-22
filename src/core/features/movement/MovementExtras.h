#pragma once
#include <cstdint>

namespace MovementExtras {

    struct Settings {
        bool  slowwalk = false;
        int   slowwalkKey = 'P';
        int   slowwalkSpeed = 33;

        bool  jumpbug = false;
        bool  fastladder = false;
        bool  edgejump = false;
        int   edgejumpKey = 'E';
        bool  edgestop = false;
        int   edgestopKey = 'N';

        bool  duckpeek = false;
    };

    bool Initialize();
    void Shutdown();

    Settings* Get();

    bool IsSlowwalk();
    void SetSlowwalk(bool enabled);
    bool IsJumpbug();
    void SetJumpbug(bool enabled);
    // Set for the tick the jumpbug actually injects its subtick sequence.
    // The NL movement port uses this to defer to jumpbug, exactly like the source.
    bool IsJumpbugActiveThisTick();
    bool IsFastladder();
    void SetFastladder(bool enabled);
    bool IsEdgejump();
    void SetEdgejump(bool enabled);
    bool IsEdgestop();
    void SetEdgestop(bool enabled);
    bool IsDuckpeek();
    void SetDuckpeek(bool enabled);
}
