#include "pch.h"
#include "SteamUser.h"
#include "../diagnostics/Log.h"
#include "../../render/Renderer.h"

#include <mutex>
#include <string>

namespace SteamUser {

    namespace {

        using AccessorFn    = void* (*)();
        using PersonaNameFn = const char* (*)(void*);
        using SteamIdFn     = unsigned long long (*)(void*);
        using AvatarFn      = int (*)(void*, unsigned long long);
        using ImageSizeFn   = bool (*)(void*, int, unsigned int*, unsigned int*);
        using ImageRgbaFn   = bool (*)(void*, int, unsigned char*, int);

        bool Resolve();

        bool SehResolve() {
            __try {
                return Resolve();
            }
            __except (EXCEPTION_EXECUTE_HANDLER) {
                return false;
            }
        }

        const char* SehPersonaName(void* friends, PersonaNameFn fn) {
            __try {
                return fn(friends);
            }
            __except (EXCEPTION_EXECUTE_HANDLER) {
                return nullptr;
            }
        }

        unsigned long long SehSteamId(void* user, SteamIdFn fn) {
            __try {
                return fn(user);
            }
            __except (EXCEPTION_EXECUTE_HANDLER) {
                return 0ull;
            }
        }

        int SehAvatar(void* friends, unsigned long long steamId, AvatarFn fn) {
            __try {
                return fn(friends, steamId);
            }
            __except (EXCEPTION_EXECUTE_HANDLER) {
                return 0;
            }
        }

        bool SehImageSize(void* utils, int handle, unsigned int* width, unsigned int* height,
            ImageSizeFn fn) {
            __try {
                return fn(utils, handle, width, height);
            }
            __except (EXCEPTION_EXECUTE_HANDLER) {
                return false;
            }
        }

        bool SehImageRgba(void* utils, int handle, unsigned char* destination, int size,
            ImageRgbaFn fn) {
            __try {
                return fn(utils, handle, destination, size);
            }
            __except (EXCEPTION_EXECUTE_HANDLER) {
                return false;
            }
        }

        std::mutex g_mutex;

        bool g_apiReady = false;
        unsigned int g_resolveTicks = 0;

        AccessorFn    g_friendsFn = nullptr;
        AccessorFn    g_userFn = nullptr;
        AccessorFn    g_utilsFn = nullptr;
        PersonaNameFn g_personaFn = nullptr;
        SteamIdFn     g_steamIdFn = nullptr;
        AvatarFn      g_avatarFn = nullptr;
        ImageSizeFn   g_imageSizeFn = nullptr;
        ImageRgbaFn   g_imageRgbaFn = nullptr;

        void* g_friends = nullptr;
        void* g_user = nullptr;
        void* g_utils = nullptr;

        std::string g_persona;
        std::string g_fallback;

        ID3D11ShaderResourceView* g_avatarView = nullptr;
        ID3D11Texture2D* g_avatarTexture = nullptr;
        int g_avatarHandle = 0;
        bool g_avatarLogged = false;

        void* FindExport(HMODULE module, const char* prefix) {
            if (!module || !prefix) return nullptr;

            const unsigned char* base = reinterpret_cast<const unsigned char*>(module);
            const IMAGE_DOS_HEADER* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
            if (dos->e_magic != IMAGE_DOS_SIGNATURE) return nullptr;

            const IMAGE_NT_HEADERS* nt =
                reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
            if (nt->Signature != IMAGE_NT_SIGNATURE) return nullptr;

            const IMAGE_DATA_DIRECTORY& directory =
                nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT];
            if (directory.VirtualAddress == 0 || directory.Size == 0) return nullptr;

            const IMAGE_EXPORT_DIRECTORY* exports =
                reinterpret_cast<const IMAGE_EXPORT_DIRECTORY*>(base + directory.VirtualAddress);
            const DWORD* names =
                reinterpret_cast<const DWORD*>(base + exports->AddressOfNames);
            const DWORD* functions =
                reinterpret_cast<const DWORD*>(base + exports->AddressOfFunctions);
            const WORD* ordinals =
                reinterpret_cast<const WORD*>(base + exports->AddressOfNameOrdinals);

            const size_t prefixLength = strlen(prefix);
            for (DWORD i = 0; i < exports->NumberOfNames; ++i) {
                const char* name = reinterpret_cast<const char*>(base + names[i]);
                if (strncmp(name, prefix, prefixLength) == 0) {
                    return const_cast<unsigned char*>(base + functions[ordinals[i]]);
                }
            }

            return nullptr;
        }

        bool Resolve() {
            HMODULE steam = GetModuleHandleA("steam_api64.dll");
            if (!steam) steam = GetModuleHandleA("steam_api.dll");
            if (!steam) return false;

            g_friendsFn = reinterpret_cast<AccessorFn>(
                FindExport(steam, "SteamAPI_SteamFriends_v"));
            g_userFn = reinterpret_cast<AccessorFn>(
                FindExport(steam, "SteamAPI_SteamUser_v"));
            g_utilsFn = reinterpret_cast<AccessorFn>(
                FindExport(steam, "SteamAPI_SteamUtils_v"));

            g_personaFn = reinterpret_cast<PersonaNameFn>(
                GetProcAddress(steam, "SteamAPI_ISteamFriends_GetPersonaName"));
            g_steamIdFn = reinterpret_cast<SteamIdFn>(
                GetProcAddress(steam, "SteamAPI_ISteamUser_GetSteamID"));
            g_avatarFn = reinterpret_cast<AvatarFn>(
                GetProcAddress(steam, "SteamAPI_ISteamFriends_GetMediumFriendAvatar"));
            g_imageSizeFn = reinterpret_cast<ImageSizeFn>(
                GetProcAddress(steam, "SteamAPI_ISteamUtils_GetImageSize"));
            g_imageRgbaFn = reinterpret_cast<ImageRgbaFn>(
                GetProcAddress(steam, "SteamAPI_ISteamUtils_GetImageRGBA"));

            if (!g_friendsFn || !g_personaFn) return false;

            g_friends = g_friendsFn();
            if (!g_friends) return false;

            if (g_userFn && g_steamIdFn) g_user = g_userFn();
            if (g_utilsFn && g_imageSizeFn && g_imageRgbaFn) g_utils = g_utilsFn();

            g_apiReady = true;
            Log("[Lavender] Steam: interfaces resolved\n");
            return true;
        }

        bool ExtractQuoted(const std::string& text, size_t from, const char* key, std::string& out) {
            const size_t keyLength = strlen(key);
            const size_t keyPos = text.find(key, from);
            if (keyPos == std::string::npos) return false;

            const size_t openQuote = text.find('"', keyPos + keyLength);
            if (openQuote == std::string::npos) return false;
            const size_t closeQuote = text.find('"', openQuote + 1);
            if (closeQuote == std::string::npos) return false;

            out.assign(text, openQuote + 1, closeQuote - openQuote - 1);
            return true;
        }

        std::string FallbackPersonaName() {
            HKEY steamKey = nullptr;
            if (RegOpenKeyExA(HKEY_CURRENT_USER, "Software\\Valve\\Steam", 0, KEY_READ, &steamKey)
                != ERROR_SUCCESS) {
                return std::string();
            }

            char steamPath[MAX_PATH] = {};
            DWORD pathSize = sizeof(steamPath);
            DWORD pathType = 0;
            const LONG pathOk = RegQueryValueExA(steamKey, "SteamPath", nullptr, &pathType,
                reinterpret_cast<LPBYTE>(steamPath), &pathSize);
            RegCloseKey(steamKey);

            if (pathOk != ERROR_SUCCESS || steamPath[0] == '\0') return std::string();

            unsigned long activeUser = 0;
            HKEY processKey = nullptr;
            if (RegOpenKeyExA(HKEY_CURRENT_USER, "Software\\Valve\\Steam\\ActiveProcess", 0,
                KEY_READ, &processKey) == ERROR_SUCCESS) {
                DWORD userSize = sizeof(activeUser);
                DWORD userType = 0;
                RegQueryValueExA(processKey, "ActiveUser", nullptr, &userType,
                    reinterpret_cast<LPBYTE>(&activeUser), &userSize);
                RegCloseKey(processKey);
            }

            std::string vdfPath = std::string(steamPath) + "\\config\\loginusers.vdf";
            std::ifstream file(vdfPath);
            if (!file.is_open()) return std::string();

            std::stringstream buffer;
            buffer << file.rdbuf();
            const std::string text = buffer.str();

            if (activeUser != 0) {
                const unsigned long long steamId64 =
                    76561197960265728ull + static_cast<unsigned long long>(activeUser);
                char idKey[64];
                snprintf(idKey, sizeof(idKey), "\"%llu\"", steamId64);

                std::string name;
                const size_t idPos = text.find(idKey);
                if (idPos != std::string::npos && ExtractQuoted(text, idPos, "\"PersonaName\"", name)) {
                    if (!name.empty()) return name;
                }
            }

            std::string name;
            if (ExtractQuoted(text, 0, "\"PersonaName\"", name)) return name;
            return std::string();
        }

        void ReleaseAvatar() {
            if (g_avatarView) { g_avatarView->Release(); g_avatarView = nullptr; }
            if (g_avatarTexture) { g_avatarTexture->Release(); g_avatarTexture = nullptr; }
        }

        bool UploadAvatar(const unsigned char* pixels, int width, int height) {
            ID3D11Device* device = Renderer::GetDevice();
            if (!device || !pixels || width <= 0 || height <= 0) return false;

            ReleaseAvatar();

            D3D11_TEXTURE2D_DESC textureDesc = {};
            textureDesc.Width = static_cast<UINT>(width);
            textureDesc.Height = static_cast<UINT>(height);
            textureDesc.MipLevels = 1;
            textureDesc.ArraySize = 1;
            textureDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
            textureDesc.SampleDesc.Count = 1;
            textureDesc.Usage = D3D11_USAGE_IMMUTABLE;
            textureDesc.BindFlags = D3D11_BIND_SHADER_RESOURCE;

            const D3D11_SUBRESOURCE_DATA initial = {
                pixels, static_cast<UINT>(width) * 4u, 0
            };

            if (FAILED(device->CreateTexture2D(&textureDesc, &initial, &g_avatarTexture))) {
                g_avatarTexture = nullptr;
                return false;
            }

            D3D11_SHADER_RESOURCE_VIEW_DESC viewDesc = {};
            viewDesc.Format = textureDesc.Format;
            viewDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
            viewDesc.Texture2D.MipLevels = 1;

            if (FAILED(device->CreateShaderResourceView(g_avatarTexture, &viewDesc, &g_avatarView))) {
                ReleaseAvatar();
                return false;
            }

            return true;
        }

        void PollAvatar() {
            if (g_avatarView || !g_apiReady) return;
            if (!g_avatarFn || !g_steamIdFn || !g_user || !g_imageSizeFn || !g_imageRgbaFn || !g_utils) {
                return;
            }

            const unsigned long long steamId = SehSteamId(g_user, g_steamIdFn);
            if (steamId == 0) return;

            const int handle = SehAvatar(g_friends, steamId, g_avatarFn);
            if (handle == 0) return;

            unsigned int width = 0;
            unsigned int height = 0;
            if (!SehImageSize(g_utils, handle, &width, &height, g_imageSizeFn)) return;
            if (width == 0 || height == 0 || width > 512 || height > 512) return;

            std::vector<unsigned char> pixels(static_cast<size_t>(width) * height * 4u);
            if (!SehImageRgba(g_utils, handle, pixels.data(),
                static_cast<int>(pixels.size()), g_imageRgbaFn)) {
                return;
            }

            if (UploadAvatar(pixels.data(), static_cast<int>(width), static_cast<int>(height))) {
                g_avatarHandle = handle;
                if (!g_avatarLogged) {
                    g_avatarLogged = true;
                    Log("[Lavender] Steam: avatar ready (%ux%u)\n", width, height);
                }
            }
        }
    }

    void Initialize() {
        g_apiReady = false;
        g_resolveTicks = 0;
    }

    void Shutdown() {
        std::lock_guard<std::mutex> lock(g_mutex);
        ReleaseAvatar();
        g_avatarHandle = 0;
        g_apiReady = false;
        g_resolveTicks = 0;
        g_persona.clear();
        g_fallback.clear();
    }

    void Update() {
        std::lock_guard<std::mutex> lock(g_mutex);

        if (!g_apiReady) {
            if (g_resolveTicks % 30 == 0) {
                if (!SehResolve() && g_fallback.empty()) {
                    g_fallback = FallbackPersonaName();
                    if (!g_fallback.empty()) {
                        Log("[Lavender] Steam: using loginusers fallback \"%s\"\n",
                            g_fallback.c_str());
                    }
                }
            }
            ++g_resolveTicks;
        }
        else if (g_resolveTicks != 0) {
            g_resolveTicks = 0;
        }

        if (g_apiReady && g_personaFn && g_friends) {
            const char* name = SehPersonaName(g_friends, g_personaFn);
            if (name && name[0] != '\0' && g_persona != name) {
                g_persona = name;
                Log("[Lavender] Steam: persona \"%s\"\n", name);
            }
        }

        if (g_persona.empty() && !g_fallback.empty()) g_persona = g_fallback;

        PollAvatar();
    }

    const char* PersonaName() {
        std::lock_guard<std::mutex> lock(g_mutex);
        if (!g_persona.empty()) return g_persona.c_str();
        return "";
    }

    void* AvatarTexture() {
        std::lock_guard<std::mutex> lock(g_mutex);
        return g_avatarView;
    }

    bool HasAvatar() {
        std::lock_guard<std::mutex> lock(g_mutex);
        return g_avatarView != nullptr;
    }
}
