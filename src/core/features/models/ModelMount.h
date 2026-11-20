#pragma once
#include <string>

namespace ModelMount {

    bool Initialize();
    void Shutdown();
    void Remount();
    bool IsReady();
    bool AssetExists(const char* vmdlPath);

    void OpenDirectory();

    const std::string& Directory();
    const std::wstring& WideDirectory();
    const std::wstring& GameDirectory();

    unsigned LinkCount();
}