#include "pch.h"
#include "ModelMount.h"
#include "core/diagnostics/Log.h"
#include <Windows.h>
#include <winioctl.h>
#include <shlobj.h>
#include <shellapi.h>
#include <filesystem>
#include <mutex>
#include <vector>
#include <cstring>
#include <cwchar>

namespace ModelMount {

    namespace {

        struct Link {
            std::wstring path;
            bool         directory;
        };

        std::mutex                g_mutex;
        std::vector<Link>         g_links;
        std::wstring              g_directory;
        std::string               g_directoryNarrow;
        std::wstring              g_gameDirectory;
        volatile LONG             g_ready = 0;

        const wchar_t* const kAssetRoots[] = {
            L"characters", L"agents", L"materials", L"models", L"particles"
        };

        std::wstring DocumentsPath() {
            PWSTR wide = nullptr;
            const HRESULT hr = SHGetKnownFolderPath(FOLDERID_Documents, KF_FLAG_DEFAULT, nullptr, &wide);
            if (SUCCEEDED(hr) && wide) {
                std::wstring out(wide);
                CoTaskMemFree(wide);
                return out;
            }
            wchar_t profile[MAX_PATH] = {};
            if (GetEnvironmentVariableW(L"USERPROFILE", profile, MAX_PATH) > 0) {
                return std::wstring(profile) + L"\\Documents";
            }
            return std::wstring();
        }

        bool Exists(const std::wstring& path) {
            return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
        }

        bool IsAssetRoot(const std::wstring& name) {
            for (const wchar_t* root : kAssetRoots) {
                if (_wcsicmp(name.c_str(), root) == 0) return true;
            }
            return false;
        }

        std::wstring StripTrailingSlash(std::wstring value) {
            while (!value.empty() && (value.back() == L'\\' || value.back() == L'/')) {
                value.pop_back();
            }
            return value;
        }

        bool CreateJunction(const std::wstring& link, const std::wstring& target) {
            if (Exists(link)) return false;
            if (!CreateDirectoryW(link.c_str(), nullptr)) {
                Log("[models] cannot create %ls (%lu)\n", link.c_str(), GetLastError());
                return false;
            }

            const HANDLE handle = CreateFileW(link.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
            if (handle == INVALID_HANDLE_VALUE) {
                RemoveDirectoryW(link.c_str());
                return false;
            }

            const std::wstring substitute = L"\\??\\" + StripTrailingSlash(target);
            const std::wstring printable = StripTrailingSlash(target);

            const DWORD substituteBytes = (DWORD)(substitute.size() * sizeof(wchar_t));
            const DWORD printableBytes = (DWORD)(printable.size() * sizeof(wchar_t));
            const DWORD pathBytes = substituteBytes + sizeof(wchar_t) + printableBytes + sizeof(wchar_t);
            const DWORD totalBytes = 8 + 8 + pathBytes;

            std::vector<BYTE> buffer(totalBytes, 0);
            BYTE* base = buffer.data();

            const DWORD tag = 0xA0000003;
            const DWORD dataLength = 8 + pathBytes;
            memcpy(base + 0, &tag, sizeof(DWORD));
            memcpy(base + 4, &dataLength, sizeof(DWORD));
            const USHORT reserved = 0;
            memcpy(base + 6, &reserved, sizeof(USHORT));

            const USHORT substituteOffset = 0;
            const USHORT substituteLength = (USHORT)substituteBytes;
            const USHORT printableOffset = (USHORT)(substituteBytes + sizeof(wchar_t));
            const USHORT printableLength = (USHORT)printableBytes;
            memcpy(base + 8, &substituteOffset, sizeof(USHORT));
            memcpy(base + 10, &substituteLength, sizeof(USHORT));
            memcpy(base + 12, &printableOffset, sizeof(USHORT));
            memcpy(base + 14, &printableLength, sizeof(USHORT));
            memcpy(base + 16, substitute.c_str(), substituteBytes);
            memcpy(base + 16 + substituteBytes + sizeof(wchar_t), printable.c_str(), printableBytes);

            DWORD returned = 0;
            const BOOL ok = DeviceIoControl(handle, FSCTL_SET_REPARSE_POINT, base, totalBytes,
                nullptr, 0, &returned, nullptr);
            const DWORD lastError = GetLastError();
            CloseHandle(handle);

            if (!ok) {
                Log("[models] junction failed for %ls (%lu)\n", link.c_str(), lastError);
                RemoveDirectoryW(link.c_str());
                return false;
            }
            return true;
        }

        void Record(const std::wstring& path, bool directory) {
            Link link;
            link.path = path;
            link.directory = directory;
            g_links.push_back(std::move(link));
        }

        void LinkFile(const std::wstring& source, const std::wstring& target) {
            if (Exists(target)) return;
            if (CreateHardLinkW(target.c_str(), source.c_str(), nullptr)) {
                Record(target, false);
                return;
            }
            if (CopyFileW(source.c_str(), target.c_str(), TRUE)) {
                Record(target, false);
            }
        }

        std::filesystem::directory_iterator OpenDirectoryIterator(const std::wstring& path, std::error_code& ec) {
            return std::filesystem::directory_iterator(path,
                std::filesystem::directory_options::skip_permission_denied, ec);
        }

        void Merge(const std::wstring& source, const std::wstring& destination, int depth) {
            if (depth > 24) return;

            const DWORD attributes = GetFileAttributesW(destination.c_str());
            if (attributes == INVALID_FILE_ATTRIBUTES) {
                if (CreateJunction(destination, source)) {
                    Record(destination, true);
                    if (g_links.size() <= 40) {
                        Log("[models] mounted %ls\n", destination.c_str());
                    }
                }
                return;
            }

            if (!(attributes & FILE_ATTRIBUTE_DIRECTORY)) return;
            if (attributes & FILE_ATTRIBUTE_REPARSE_POINT) return;

            std::error_code ec;
            auto it = OpenDirectoryIterator(source, ec);
            const std::filesystem::directory_iterator end;

            for (; !ec && it != end; it.increment(ec)) {
                const std::wstring name = it->path().filename().wstring();

                std::error_code typeEc;
                if (it->is_directory(typeEc)) {
                    Merge(it->path().wstring(), destination + L"\\" + name, depth + 1);
                    continue;
                }

                std::error_code fileEc;
                if (!it->is_regular_file(fileEc)) continue;
                LinkFile(it->path().wstring(), destination + L"\\" + name);
            }
        }

        struct RootGroup {
            std::wstring              name;
            std::vector<std::wstring> sources;
        };

        void AddRoot(std::vector<RootGroup>& groups, const std::wstring& source, const std::wstring& name) {
            for (RootGroup& group : groups) {
                if (_wcsicmp(group.name.c_str(), name.c_str()) == 0) {
                    group.sources.push_back(source);
                    return;
                }
            }
            RootGroup group;
            group.name = name;
            group.sources.push_back(source);
            groups.push_back(std::move(group));
        }

        void CollectRoots(const std::wstring& directory, int depth, std::vector<RootGroup>& groups) {
            if (depth > 3) return;

            std::error_code ec;
            auto it = OpenDirectoryIterator(directory, ec);
            const std::filesystem::directory_iterator end;

            for (; !ec && it != end; it.increment(ec)) {
                std::error_code typeEc;
                if (!it->is_directory(typeEc)) continue;

                const std::wstring name = it->path().filename().wstring();
                if (IsAssetRoot(name)) {
                    AddRoot(groups, it->path().wstring(), name);
                    continue;
                }
                CollectRoots(it->path().wstring(), depth + 1, groups);
            }
        }

        bool ContainsNoCase(const std::vector<std::wstring>& names, const std::wstring& value) {
            for (const std::wstring& name : names) {
                if (_wcsicmp(name.c_str(), value.c_str()) == 0) return true;
            }
            return false;
        }

        void MergeGroup(const std::vector<std::wstring>& sources, const std::wstring& destination, int depth) {
            if (sources.empty() || depth > 24) return;
            if (sources.size() == 1) {
                Merge(sources.front(), destination, depth);
                return;
            }

            const DWORD attributes = GetFileAttributesW(destination.c_str());
            if (attributes == INVALID_FILE_ATTRIBUTES) {
                const BOOL created = CreateDirectoryW(destination.c_str(), nullptr);
                const DWORD lastError = GetLastError();
                if (!created && lastError != ERROR_ALREADY_EXISTS) {
                    Log("[models] cannot create %ls (%lu)\n", destination.c_str(), lastError);
                    return;
                }
                Record(destination, true);
            }
            else if (!(attributes & FILE_ATTRIBUTE_DIRECTORY)) {
                return;
            }
            else if (attributes & FILE_ATTRIBUTE_REPARSE_POINT) {
                return;
            }

            std::vector<std::wstring> names;
            for (const std::wstring& source : sources) {
                std::error_code ec;
                auto it = OpenDirectoryIterator(source, ec);
                const std::filesystem::directory_iterator end;

                for (; !ec && it != end; it.increment(ec)) {
                    const std::wstring name = it->path().filename().wstring();
                    if (!ContainsNoCase(names, name)) names.push_back(name);
                }
            }

            for (const std::wstring& name : names) {
                std::vector<std::wstring> childDirectories;
                std::wstring childFile;
                for (const std::wstring& source : sources) {
                    const std::wstring candidate = source + L"\\" + name;
                    const DWORD childAttributes = GetFileAttributesW(candidate.c_str());
                    if (childAttributes == INVALID_FILE_ATTRIBUTES) continue;
                    if (childAttributes & FILE_ATTRIBUTE_DIRECTORY) childDirectories.push_back(candidate);
                    else if (childFile.empty()) childFile = candidate;
                }

                const std::wstring target = destination + L"\\" + name;
                if (!childDirectories.empty()) MergeGroup(childDirectories, target, depth + 1);
                else if (!childFile.empty()) LinkFile(childFile, target);
            }
        }

        void MountTree() {
            if (g_directory.empty() || g_gameDirectory.empty()) return;

            std::vector<RootGroup> groups;
            CollectRoots(g_directory, 0, groups);

            for (const RootGroup& group : groups) {
                MergeGroup(group.sources, g_gameDirectory + L"\\" + group.name, 0);
            }

            int verified = 0;
            for (const RootGroup& group : groups) {
                if (Exists(g_gameDirectory + L"\\" + group.name)) verified++;
                else Log("[models] warning: %ls is not reachable from the game folder\n", group.name.c_str());
            }
            Log("[models] mount: %d link(s), %d/%d root(s) reachable\n",
                (int)g_links.size(), verified, (int)groups.size());
        }

        std::wstring ResolveGameDirectory() {
            const HMODULE module = GetModuleHandleW(L"filesystem_stdio.dll");
            if (!module) return std::wstring();

            wchar_t path[MAX_PATH] = {};
            const DWORD length = GetModuleFileNameW(module, path, MAX_PATH);
            if (length == 0 || length >= MAX_PATH) return std::wstring();

            std::filesystem::path file(path);
            const std::filesystem::path game = file.parent_path().parent_path().parent_path();
            const std::filesystem::path csgo = game / "csgo";
            if (!Exists(csgo.wstring())) return std::wstring();
            return csgo.wstring();
        }
    }

    bool Initialize() {
        if (g_ready != 0) return true;

        const std::wstring documents = DocumentsPath();
        if (documents.empty()) {
            Log("[models] documents folder unresolved\n");
            return false;
        }

        std::lock_guard<std::mutex> lock(g_mutex);

        g_directory = documents + L"\\lavender\\models";
        std::error_code ec;
        std::filesystem::create_directories(g_directory, ec);

        const int narrowLength = WideCharToMultiByte(CP_UTF8, 0, g_directory.c_str(), -1, nullptr, 0, nullptr, nullptr);
        if (narrowLength > 1) {
            std::string narrow((size_t)narrowLength - 1, '\0');
            WideCharToMultiByte(CP_UTF8, 0, g_directory.c_str(), -1, narrow.data(), narrowLength, nullptr, nullptr);
            g_directoryNarrow = narrow;
        }

        g_gameDirectory = ResolveGameDirectory();
        if (g_gameDirectory.empty()) {
            Log("[models] game folder unresolved, models will not load\n");
        }

        InterlockedExchange(&g_ready, 1);
        Log("[models] root %ls\n", g_directory.c_str());
        Log("[models] game %ls\n", g_gameDirectory.c_str());
        return true;
    }

    void Remount() {
        if (g_ready == 0) return;
        std::lock_guard<std::mutex> lock(g_mutex);
        if (g_gameDirectory.empty()) return;
        MountTree();
    }

    void Shutdown() {
        std::lock_guard<std::mutex> lock(g_mutex);
        for (auto it = g_links.rbegin(); it != g_links.rend(); ++it) {
            const DWORD attributes = GetFileAttributesW(it->path.c_str());
            if (attributes == INVALID_FILE_ATTRIBUTES) continue;
            if (it->directory) {
                RemoveDirectoryW(it->path.c_str());
            }
            else {
                DeleteFileW(it->path.c_str());
            }
        }
        g_links.clear();
        InterlockedExchange(&g_ready, 0);
    }

    bool IsReady() {
        return g_ready != 0;
    }

    bool AssetExists(const char* vmdlPath) {
        if (!vmdlPath || vmdlPath[0] == '\0' || g_gameDirectory.empty()) return false;

        const int wideLength = MultiByteToWideChar(CP_UTF8, 0, vmdlPath, -1, nullptr, 0);
        if (wideLength <= 1) return false;

        std::wstring wide((size_t)wideLength - 1, L'\0');
        MultiByteToWideChar(CP_UTF8, 0, vmdlPath, -1, wide.data(), wideLength);
        for (wchar_t& c : wide) {
            if (c == L'/') c = L'\\';
        }

        std::wstring full = g_gameDirectory + L"\\" + wide;
        full += L"_c";
        return Exists(full);
    }

    void OpenDirectory() {
        if (g_directory.empty()) return;
        ShellExecuteW(nullptr, L"open", g_directory.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    }

    const std::string& Directory() {
        return g_directoryNarrow;
    }

    const std::wstring& WideDirectory() {
        return g_directory;
    }

    const std::wstring& GameDirectory() {
        return g_gameDirectory;
    }

    unsigned LinkCount() {
        std::lock_guard<std::mutex> lock(g_mutex);
        return (unsigned)g_links.size();
    }
}