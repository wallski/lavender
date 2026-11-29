#pragma once

namespace Crash {

    void Install();
    void Shutdown();
    void Beat(const char* tag, unsigned long long a = 0, unsigned long long b = 0);

}