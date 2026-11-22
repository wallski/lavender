#pragma once
#include <string>

namespace Flow {

    void Initialize();
    void Shutdown();

    void Start();
    void Cancel();

    bool Busy();
    std::string Status();
    std::string Hint();

    bool ConsoleEnabled();
    void SetConsoleEnabled(bool value);

    bool TakeInjectedEvent();

}
