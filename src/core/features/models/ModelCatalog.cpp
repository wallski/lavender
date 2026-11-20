#include "pch.h"
#include "ModelCatalog.h"
#include "ModelMount.h"
#include "core/diagnostics/Log.h"
#include <Windows.h>
#include <filesystem>
#include <mutex>
#include <thread>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <cwctype>
#include <string>
#include <unordered_map>
#include <vector>

namespace ModelCatalog {

    namespace {

        std::mutex          g_mutex;
        std::vector<Model>  g_models;
        std::thread         g_worker;
        volatile LONG       g_scanning = 0;
        volatile LONG       g_revision = 0;
        volatile LONG       g_shutdown = 0;
        bool                g_initialized = false;

        const wchar_t* const kRoots[] = {
            L"characters", L"agents", L"materials", L"models", L"particles", L"phase2"
        };

        bool IsRoot(const std::wstring& segment) {
            for (const wchar_t* root : kRoots) {
                if (_wcsicmp(segment.c_str(), root) == 0) return true;
            }
            return false;
        }

        bool EndsWith(const std::wstring& value, const wchar_t* suffix) {
            const std::size_t length = wcslen(suffix);
            return value.size() >= length &&
                _wcsicmp(value.c_str() + value.size() - length, suffix) == 0;
        }

        bool IsExcluded(const std::wstring& lower) {
            if (lower.find(L"\\arms\\") != std::wstring::npos) return true;
            if (lower.find(L"\\arm\\") != std::wstring::npos) return true;
            if (lower.find(L"2dlod") != std::wstring::npos) return true;

            const std::wstring name = std::filesystem::path(lower).filename().wstring();
            if (name.size() < 8) return true;
            if (EndsWith(name, L"_arms.vmdl_c")) return true;
            if (EndsWith(name, L"_arm.vmdl_c")) return true;
            if (EndsWith(name, L"_hands.vmdl_c")) return true;
            if (EndsWith(name, L"_hand.vmdl_c")) return true;
            if (EndsWith(name, L"_hb.vmdl_c")) return true;
            if (EndsWith(name, L"_nohitbox.vmdl_c")) return true;
            return false;
        }

        std::wstring ToLower(std::wstring value) {
            for (wchar_t& c : value) c = (wchar_t)towlower(c);
            return value;
        }

        int TextureNameScore(const std::wstring& lowerName) {
            struct Keyword {
                const wchar_t* text;
                int            weight;
            };

            static const Keyword kGood[] = {
                { L"face", 10 }, { L"color", 4 }, { L"diffuse", 4 }, { L"albedo", 4 },
                { L"basecolor", 4 }, { L"texture", 3 }, { L"body", 3 }, { L"skin", 3 },
                { L"_png_", 2 }, { L"_tga_", 2 }
            };
            static const Keyword kBad[] = {
                { L"normal", -5 }, { L"_n_", -3 }, { L"mask", -4 }, { L"metal", -4 },
                { L"rough", -4 }, { L"_ao", -4 }, { L"glow", -3 }, { L"selfillum", -4 },
                { L"vmorf", -5 }, { L"vmat_g", -5 }, { L"_g_t", -4 }, { L"spec", -3 },
                { L"emis", -3 }, { L"height", -3 }, { L"alpha", -2 }
            };

            int score = 0;
            for (const Keyword& keyword : kGood) {
                if (lowerName.find(keyword.text) != std::wstring::npos) score += keyword.weight;
            }
            for (const Keyword& keyword : kBad) {
                if (lowerName.find(keyword.text) != std::wstring::npos) score += keyword.weight;
            }
            return score;
        }

        struct TextureInfo {
            std::wstring  path;
            int           nameScore = 0;
            std::uint64_t size = 0;
        };

        std::unordered_map<std::wstring, TextureInfo>               g_textures;
        std::unordered_map<std::wstring, std::vector<std::wstring>> g_texturesByDir;
        std::unordered_map<std::wstring, std::vector<std::wstring>> g_materialTextures;

        bool PreviewUsable(const std::wstring& path) {
            FILE* file = nullptr;
            if (_wfopen_s(&file, path.c_str(), L"rb") != 0 || !file) return false;

            std::uint8_t header[8192];
            const std::size_t got = fread(header, 1, sizeof(header), file);
            fclose(file);
            if (got < 64) return false;

            std::uint32_t blockOffset = 0;
            std::uint32_t blockCount = 0;
            memcpy(&blockOffset, header + 8, 4);
            memcpy(&blockCount, header + 12, 4);
            if (blockOffset > 4096 || blockCount == 0 || blockCount > 64) return false;

            const std::size_t table = 8 + blockOffset;
            for (std::uint32_t i = 0; i < blockCount; i++) {
                const std::size_t pos = table + (std::size_t)i * 12;
                if (pos + 12 > got) return false;
                if (memcmp(header + pos, "DATA", 4) != 0) continue;

                std::uint32_t relative = 0;
                std::uint32_t size = 0;
                memcpy(&relative, header + pos + 4, 4);
                memcpy(&size, header + pos + 8, 4);

                const std::size_t dataOffset = pos + 4 + relative;
                if (size < 32 || dataOffset + 32 > got) return false;

                const std::uint8_t* data = header + dataOffset;
                const std::uint8_t format = data[26];
                const std::uint8_t mips = data[27];
                std::uint16_t width = 0;
                std::uint16_t height = 0;
                memcpy(&width, data + 20, 2);
                memcpy(&height, data + 22, 2);

                return (format == 1 || format == 20) && mips > 0 && width > 0 && height > 0;
            }
            return false;
        }

        void IndexTexture(const std::filesystem::path& full, std::uint64_t size) {
            if (size < 32 * 1024) return;

            const int score = TextureNameScore(ToLower(full.filename().wstring()));
            if (score < -3) return;

            TextureInfo info;
            info.path = full.wstring();
            info.nameScore = score;
            info.size = size;

            const std::wstring key = ToLower(info.path);
            g_texturesByDir[ToLower(full.parent_path().wstring())].push_back(key);
            g_textures.emplace(key, std::move(info));
        }

        bool ReadWholeFile(const std::wstring& path, std::vector<char>& out) {
            FILE* file = nullptr;
            if (_wfopen_s(&file, path.c_str(), L"rb") != 0 || !file) return false;

            fseek(file, 0, SEEK_END);
            const long length = ftell(file);
            if (length <= 0 || length > 192 * 1024 * 1024) {
                fclose(file);
                return false;
            }

            out.resize((std::size_t)length);
            fseek(file, 0, SEEK_SET);
            const std::size_t got = fread(out.data(), 1, out.size(), file);
            fclose(file);
            out.resize(got);
            return got != 0;
        }

        bool IsPathChar(unsigned char c) {
            return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                c == '_' || c == '-' || c == '.' || c == '/' || c == '\\';
        }

        unsigned char LowerByte(unsigned char c) {
            return (c >= 'A' && c <= 'Z') ? (unsigned char)(c - 'A' + 'a') : c;
        }

        bool ContainsNoCase(const std::vector<char>& data, const char* needle) {
            const std::size_t needleLength = strlen(needle);
            if (needleLength == 0 || data.size() < needleLength) return false;

            const unsigned char* bytes = (const unsigned char*)data.data();
            for (std::size_t i = 0; i + needleLength <= data.size(); i++) {
                bool match = true;
                for (std::size_t k = 0; k < needleLength; k++) {
                    if (LowerByte(bytes[i + k]) != (unsigned char)needle[k]) {
                        match = false;
                        break;
                    }
                }
                if (match) return true;
            }
            return false;
        }

        void ExtractRefs(const std::vector<char>& data, const char* extension, std::vector<std::wstring>& out) {
            const std::size_t length = data.size();
            const std::size_t extLength = strlen(extension);
            if (length < extLength) return;

            const unsigned char* bytes = (const unsigned char*)data.data();
            for (std::size_t i = 0; i + extLength <= length; i++) {
                bool match = true;
                for (std::size_t k = 0; k < extLength; k++) {
                    if (LowerByte(bytes[i + k]) != (unsigned char)extension[k]) {
                        match = false;
                        break;
                    }
                }
                if (!match) continue;

                const std::size_t end = i + extLength;
                std::size_t start = i;
                while (start > 0 && IsPathChar(bytes[start - 1])) start--;

                std::wstring value;
                bool hasSlash = false;
                for (std::size_t k = start; k < end; k++) {
                    const unsigned char c = bytes[k];
                    if (c == '/' || c == '\\') {
                        hasSlash = true;
                        value.push_back(L'\\');
                    }
                    else {
                        value.push_back((wchar_t)c);
                    }
                }
                if (hasSlash && value.size() >= 7 && out.size() < 512) {
                    out.push_back(std::move(value));
                }
                i = end - 1;
            }
        }

        void CollectMaterialTextures(const std::vector<char>& modelData, std::vector<std::wstring>& out) {
            std::vector<std::wstring> materials;
            ExtractRefs(modelData, ".vmat", materials);
            if (materials.empty()) return;

            const std::wstring root = ModelMount::WideDirectory();
            if (root.empty()) return;

            std::vector<std::wstring> uniqueMaterials;
            for (const std::wstring& material : materials) {
                bool duplicate = false;
                for (const std::wstring& seen : uniqueMaterials) {
                    if (_wcsicmp(seen.c_str(), material.c_str()) == 0) {
                        duplicate = true;
                        break;
                    }
                }
                if (!duplicate) uniqueMaterials.push_back(material);
            }

            for (const std::wstring& material : uniqueMaterials) {
                if (out.size() >= 512) break;

                const std::wstring materialFile = root + L"\\" + material + L"_c";
                const std::wstring key = ToLower(materialFile);

                auto it = g_materialTextures.find(key);
                if (it == g_materialTextures.end()) {
                    std::vector<std::wstring> textures;

                    std::vector<char> materialData;
                    if (ReadWholeFile(materialFile, materialData)) {
                        std::vector<std::wstring> refs;
                        ExtractRefs(materialData, ".vtex", refs);
                        for (const std::wstring& ref : refs) {
                            textures.push_back(root + L"\\" + ref + L"_c");
                        }
                    }
                    it = g_materialTextures.emplace(key, std::move(textures)).first;
                }

                out.insert(out.end(), it->second.begin(), it->second.end());
            }
        }

        std::string NarrowUtf8(const std::wstring& value) {
            if (value.empty()) return std::string();
            const int length = WideCharToMultiByte(CP_UTF8, 0, value.c_str(), -1, nullptr, 0, nullptr, nullptr);
            if (length <= 1) return std::string();
            std::string out((std::size_t)length - 1, '\0');
            WideCharToMultiByte(CP_UTF8, 0, value.c_str(), -1, out.data(), length, nullptr, nullptr);
            return out;
        }

        std::string Prettify(const std::wstring& stem) {
            std::wstring text = stem;
            if (text.size() > 4 && _wcsicmp(text.c_str() + text.size() - 4, L"_ag2") == 0) {
                text.resize(text.size() - 4);
            }
            if (text.size() > 2 && _wcsicmp(text.c_str() + text.size() - 2, L"_t") == 0) {
                text.resize(text.size() - 2);
            }
            if (text.size() > 3 && _wcsicmp(text.c_str() + text.size() - 3, L"_ct") == 0) {
                text.resize(text.size() - 3);
            }

            std::string out;
            out.reserve(text.size());
            bool capital = true;
            bool lastSpace = true;
            for (const wchar_t c : text) {
                if (c == L'_' || c == L'-') {
                    if (!lastSpace) out.push_back(' ');
                    lastSpace = true;
                    capital = true;
                    continue;
                }
                wchar_t ch = c;
                if (capital && ch >= L'a' && ch <= L'z') ch = (wchar_t)(ch - L'a' + L'A');
                capital = false;
                lastSpace = false;
                out.push_back(ch >= 32 && ch < 127 ? (char)ch : '?');
            }
            if (out.empty()) out = "Model";
            return out;
        }

        struct PendingModel {
            Model                        model;
            std::filesystem::path        modelDirectory;
            std::filesystem::path        parentDirectory;
            std::wstring                 filePath;
        };

        void Scan() {
            const ULONGLONG scanStart = GetTickCount64();
            std::vector<PendingModel> pending;
            const std::wstring root = ModelMount::WideDirectory();

            g_textures.clear();
            g_texturesByDir.clear();
            g_materialTextures.clear();

            if (!root.empty()) {
                std::error_code ec;
                std::filesystem::recursive_directory_iterator it(
                    root, std::filesystem::directory_options::skip_permission_denied, ec);
                const std::filesystem::recursive_directory_iterator end;

                for (; !ec && it != end && g_shutdown == 0; it.increment(ec)) {
                    std::error_code fileEc;
                    if (!it->is_regular_file(fileEc)) continue;

                    const std::filesystem::path& full = it->path();
                    const std::wstring extension = ToLower(full.extension().wstring());
                    if (extension == L".vtex_c") {
                        std::error_code sizeEc;
                        const std::uint64_t size = (std::uint64_t)it->file_size(sizeEc);
                        if (!sizeEc) IndexTexture(full, size);
                        continue;
                    }
                    if (extension != L".vmdl_c") continue;

                    std::error_code relEc;
                    const std::filesystem::path relative =
                        std::filesystem::relative(full, root, relEc);
                    if (relEc || relative.empty()) continue;

                    const std::wstring lower = ToLower(relative.wstring());
                    if (IsExcluded(lower)) continue;

                    std::vector<std::wstring> parts;
                    for (const auto& part : relative) parts.push_back(part.wstring());
                    if (parts.size() < 3) continue;

                    size_t rootIndex = parts.size();
                    for (size_t i = 0; i < parts.size() && i < 4; ++i) {
                        if (IsRoot(parts[i])) {
                            rootIndex = i;
                            break;
                        }
                    }
                    if (rootIndex >= parts.size()) continue;
                    if (rootIndex >= parts.size() - 1) continue;

                    std::string path;
                    for (size_t i = rootIndex; i < parts.size(); ++i) {
                        if (!path.empty()) path.push_back('/');
                        for (const wchar_t c : parts[i]) path.push_back(c < 128 ? (char)c : '?');
                    }
                    if (path.size() > 2 && path.compare(path.size() - 2, 2, "_c") == 0) {
                        path.resize(path.size() - 2);
                    }

                    const std::wstring stem = full.stem().wstring();
                    PendingModel entry;
                    Model& model = entry.model;
                    model.name = Prettify(stem);
                    size_t packIndex = parts.size() - 2;
                    if (packIndex > 0 && _wcsicmp(parts[packIndex].c_str(), stem.c_str()) == 0) {
                        packIndex--;
                    }
                    model.pack.clear();
                    bool packValid = true;
                    for (const wchar_t c : parts[packIndex]) {
                        if (c < 32 || c > 126) {
                            packValid = false;
                            break;
                        }
                        model.pack.push_back((char)c);
                    }
                    if (!packValid) model.pack.clear();
                    model.path = path;
                    model.ag2 = stem.size() > 4 &&
                        _wcsicmp(stem.c_str() + stem.size() - 4, L"_ag2") == 0;

                    entry.modelDirectory = full.parent_path();
                    entry.parentDirectory = entry.modelDirectory.parent_path();
                    entry.filePath = full.wstring();
                    pending.push_back(std::move(entry));
                }
            }

            std::vector<Model> found;
            found.reserve(pending.size());

            struct Candidate {
                std::wstring  path;
                int           score;
                std::uint64_t size;
            };

            for (PendingModel& entry : pending) {
                std::vector<char> modelData;
                if (!ReadWholeFile(entry.filePath, modelData)) continue;
                if (!ContainsNoCase(modelData, "clavicle")) continue;

                std::vector<Candidate> candidates;

                auto add = [&](const std::wstring& path, int score, std::uint64_t size) {
                    candidates.push_back(Candidate{ path, score, size });
                };

                auto consider = [&](const std::wstring& path) {
                    const auto it = g_textures.find(ToLower(path));
                    if (it == g_textures.end()) return;
                    add(it->second.path, it->second.nameScore, it->second.size);
                };

                const std::filesystem::path pickDirectories[] = {
                    entry.modelDirectory,
                    entry.modelDirectory / L"materials",
                    entry.modelDirectory / L"textures",
                    entry.modelDirectory / L"texture",
                    entry.parentDirectory,
                    entry.parentDirectory / L"materials",
                    entry.parentDirectory / L"textures"
                };

                for (const std::filesystem::path& directory : pickDirectories) {
                    const auto it = g_texturesByDir.find(ToLower(directory.wstring()));
                    if (it == g_texturesByDir.end()) continue;
                    for (const std::wstring& path : it->second) consider(path);
                }

                std::vector<std::wstring> materialTextures;
                CollectMaterialTextures(modelData, materialTextures);
                for (const std::wstring& path : materialTextures) {
                    const auto it = g_textures.find(ToLower(path));
                    if (it != g_textures.end()) {
                        add(it->second.path, it->second.nameScore + 2, it->second.size);
                        continue;
                    }

                    const int score = TextureNameScore(
                        ToLower(std::filesystem::path(path).filename().wstring()));
                    if (score < -3) continue;

                    std::error_code sizeEc;
                    const std::uint64_t size =
                        (std::uint64_t)std::filesystem::file_size(path, sizeEc);
                    if (sizeEc) continue;
                    add(path, score + 2, size);
                }

                std::sort(candidates.begin(), candidates.end(),
                    [](const Candidate& a, const Candidate& b) {
                        if (a.score != b.score) return a.score > b.score;
                        return a.size > b.size;
                    });

                std::vector<std::wstring> tried;
                int attempts = 0;
                for (const Candidate& candidate : candidates) {
                    if (attempts >= 8) break;

                    const std::wstring key = ToLower(candidate.path);
                    bool duplicate = false;
                    for (const std::wstring& seen : tried) {
                        if (seen == key) {
                            duplicate = true;
                            break;
                        }
                    }
                    if (duplicate) continue;

                    tried.push_back(key);
                    attempts++;
                    if (PreviewUsable(candidate.path)) {
                        entry.model.preview = NarrowUtf8(candidate.path);
                        break;
                    }
                }

                found.push_back(std::move(entry.model));
            }

            std::sort(found.begin(), found.end(), [](const Model& a, const Model& b) {
                const int byName = _stricmp(a.name.c_str(), b.name.c_str());
                if (byName != 0) return byName < 0;
                const int byPack = _stricmp(a.pack.c_str(), b.pack.c_str());
                if (byPack != 0) return byPack < 0;
                return _stricmp(a.path.c_str(), b.path.c_str()) < 0;
            });

            found.erase(std::unique(found.begin(), found.end(), [](const Model& a, const Model& b) {
                return _stricmp(a.path.c_str(), b.path.c_str()) == 0;
            }), found.end());

            const int total = (int)found.size();
            int previews = 0;
            for (const Model& model : found) {
                if (!model.preview.empty()) previews++;
            }
            {
                std::lock_guard<std::mutex> lock(g_mutex);
                g_models.swap(found);
            }

            InterlockedIncrement(&g_revision);
            Log("[models] catalog: %d entries (%d with preview) in %llu ms\n",
                total, previews, (unsigned long long)(GetTickCount64() - scanStart));
            InterlockedExchange(&g_scanning, 0);
        }
    }

    void Initialize() {
        if (g_initialized) return;
        g_initialized = true;
        Refresh();
    }

    void Shutdown() {
        InterlockedExchange(&g_shutdown, 1);
        if (g_worker.joinable()) g_worker.join();
        g_initialized = false;
    }

    void Refresh() {
        if (InterlockedExchange(&g_scanning, 1) != 0) return;
        if (!ModelMount::IsReady()) {
            InterlockedExchange(&g_scanning, 0);
            return;
        }
        if (g_worker.joinable()) g_worker.join();
        g_worker = std::thread([] {
            try {
                ModelMount::Remount();
                Scan();
            }
            catch (...) {
                Log("[models] catalog scan failed\n");
                InterlockedExchange(&g_scanning, 0);
            }
        });
    }

    bool Scanning() {
        return g_scanning != 0;
    }

    unsigned Revision() {
        return (unsigned)g_revision;
    }

    int Count() {
        std::lock_guard<std::mutex> lock(g_mutex);
        return (int)g_models.size();
    }

    std::vector<Model> Snapshot() {
        std::lock_guard<std::mutex> lock(g_mutex);
        return g_models;
    }

    bool Find(const char* path, Model* out) {
        if (!path || !path[0]) return false;
        std::lock_guard<std::mutex> lock(g_mutex);
        for (const Model& model : g_models) {
            if (_stricmp(model.path.c_str(), path) == 0) {
                if (out) *out = model;
                return true;
            }
        }
        return false;
    }
}