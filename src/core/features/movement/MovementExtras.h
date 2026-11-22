#pragma once
#include <cstdint>

namespace MovementExtras {

    struct Settings {
        bool  slowwalk = false;
        int   slowwalkKey = 'P';
        int   slowwalkSpeed = 33;

        bool  edgestop = false;
        int   edgestopKey = 'N';

        bool  duckpeek = false;
    };

    bool Initialize();
    void Shutdown();

    Settings* Get();

    bool IsSlowwalk();
    void SetSlowwalk(bool enabled);
    bool IsEdgestop();
    void SetEdgestop(bool enabled);
    bool IsDuckpeek();
    void SetDuckpeek(bool enabled);
}
