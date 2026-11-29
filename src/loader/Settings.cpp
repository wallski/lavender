#include "pch.h"
#include "loader/Settings.h"
#include <cstdlib>
#include <cstring>

namespace Settings {

namespace {

    std::map<std::string, std::string> g_values;
    bool g_loaded = false;
    std::string g_path;

    std::string Trim(const std::string& s) {
        const size_t a = s.find_first_not_of(" \t\r\n");
        if (a == std::string::npos) return "";
        const size_t b = s.find_last_not_of(" \t\r\n");
        return s.substr(a, b - a + 1);
    }

}

std::string FilePath() { return g_path; }

void Initialize() {
    HMODULE hm = NULL;
    GetModuleHandleExA(
        GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
        (LPCSTR)&Initialize, &hm);
    char path[MAX_PATH] = { 0 };
    GetModuleFileNameA(hm, path, MAX_PATH);
    std::string dir(path);
    const size_t p = dir.find_last_of("\\/");
    if (p != std::string::npos) dir = dir.substr(0, p);
    g_path = dir + "\\lavender_loader.ini";

    std::ifstream f(g_path);
    if (f.is_open()) {
        std::string line;
        while (std::getline(f, line)) {
            const std::string t = Trim(line);
            if (t.empty() || t[0] == ';' || t[0] == '#') continue;
            const size_t eq = t.find('=');
            if (eq == std::string::npos) continue;
            const std::string k = Trim(t.substr(0, eq));
            const std::string v = Trim(t.substr(eq + 1));
            if (!k.empty()) g_values[k] = v;
        }
    }
    g_loaded = true;
}

std::string Get(const char* key, const char* fallback) {
    const auto it = g_values.find(key);
    return it == g_values.end() ? std::string(fallback) : it->second;
}

int GetInt(const char* key, int fallback) {
    const std::string v = Get(key, "");
    if (v.empty()) return fallback;
    return (int)strtol(v.c_str(), nullptr, 10);
}

bool GetBool(const char* key, bool fallback) {
    const std::string v = Get(key, "");
    if (v.empty()) return fallback;
    return v == "1" || v == "true" || v == "yes";
}

void Set(const char* key, const std::string& value) { g_values[key] = value; }
void SetInt(const char* key, int value) { g_values[key] = std::to_string(value); }
void SetBool(const char* key, bool value) { g_values[key] = value ? "1" : "0"; }

void Save() {
    if (!g_loaded) return;
    std::ofstream f(g_path, std::ios::trunc);
    if (!f.is_open()) return;
    for (const auto& kv : g_values) f << kv.first << "=" << kv.second << "\n";
}

}
