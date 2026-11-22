#pragma once
#include <string>

namespace Settings {

    void Initialize();

    std::string Get(const char* key, const char* fallback = "");
    int GetInt(const char* key, int fallback = 0);
    bool GetBool(const char* key, bool fallback = false);

    void Set(const char* key, const std::string& value);
    void SetInt(const char* key, int value);
    void SetBool(const char* key, bool value);

    void Save();

    std::string FilePath();

    std::string Obfuscate(const std::string& in);
    std::string Deobfuscate(const std::string& in);

}
