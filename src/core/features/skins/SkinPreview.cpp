#include "pch.h"
#include "SkinPreview.h"
#include "SkinPreviewTable.h"
#include "core/diagnostics/Log.h"
#include "render/Renderer.h"
#include <cstdio>
#include <cstring>
#include <objbase.h>
#include <wincodec.h>

#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")

namespace SkinPreview {

    namespace {

        struct VpkEntry {
            std::uint16_t archive;
            std::uint32_t offset;
            std::uint32_t length;
        };

        struct Texture {
            ID3D11Texture2D*          texture;
            ID3D11ShaderResourceView* view;
            std::uint64_t             lastUse;
        };

        constexpr std::uint16_t kArchiveInline = 0x7FFF;
        constexpr int           kMaxUploadsPerFrame = 6;
        constexpr std::size_t   kMaxTextures = 192;

        bool          g_vpkTried = false;
        bool          g_vpkReady = false;
        std::uint32_t g_vpkVersion = 2;
        std::uint32_t g_treeSize = 0;
        FILE*         g_dirFile = nullptr;

        std::map<int, FILE*>                          g_partFiles;
        std::unordered_map<std::string, VpkEntry>     g_index;
        std::unordered_map<std::string, Texture>      g_textures;
        std::uint64_t                                 g_frame = 0;
        int                                           g_uploadsThisFrame = 0;

        bool StartsWith(const std::string& value, const char* prefix) {
            const std::size_t len = strlen(prefix);
            return value.size() >= len && memcmp(value.data(), prefix, len) == 0;
        }

        bool ReadCString(const char*& cursor, const char* end, std::string& out) {
            out.clear();
            while (cursor < end && *cursor) out.push_back(*cursor++);
            if (cursor >= end) return false;
            cursor++;
            return true;
        }

        void ParseTree(const std::vector<char>& tree) {
            const char* cursor = tree.data();
            const char* end = cursor + tree.size();

            while (cursor < end) {
                std::string extension;
                if (!ReadCString(cursor, end, extension)) break;
                if (extension.empty()) break;

                while (true) {
                    std::string directory;
                    if (!ReadCString(cursor, end, directory)) { cursor = end; break; }
                    if (directory.empty()) break;

                    while (true) {
                        std::string name;
                        if (!ReadCString(cursor, end, name)) { cursor = end; break; }
                        if (name.empty()) break;
                        if (cursor + 18 > end) { cursor = end; break; }

                        std::uint16_t preload = 0;
                        VpkEntry entry = {};
                        memcpy(&entry.archive, cursor + 6, 2);
                        memcpy(&preload, cursor + 4, 2);
                        memcpy(&entry.offset, cursor + 8, 4);
                        memcpy(&entry.length, cursor + 12, 4);
                        cursor += 18;

                        if (preload > 0) {
                            cursor += preload;
                            if (cursor > end) { cursor = end; break; }
                        }

                        if (extension != "vtex_c" || preload != 0) continue;
                        if (!StartsWith(directory, "panorama/images/econ")) continue;

                        std::string full;
                        full.reserve(directory.size() + name.size() + extension.size() + 3);
                        full += directory;
                        full += "/";
                        full += name;
                        full += ".";
                        full += extension;
                        if (full[0] == ' ' || full[0] == '/') full.erase(0, 1);

                        g_index.emplace(std::move(full), entry);
                    }
                }
            }
        }

        std::string LocateVpk() {
            HMODULE client = GetModuleHandleA("client.dll");
            if (!client) return std::string();

            char path[MAX_PATH] = {};
            const DWORD length = GetModuleFileNameA(client, path, MAX_PATH);
            if (length == 0 || length >= MAX_PATH) return std::string();

            std::string directory(path, length);
            for (int i = 0; i < 3; i++) {
                const std::size_t pos = directory.find_last_of("\\/");
                if (pos == std::string::npos) return std::string();
                directory.erase(pos);
            }

            return directory + "\\pak01_dir.vpk";
        }

        bool InitVpk() {
            if (g_vpkTried) return g_vpkReady;
            g_vpkTried = true;

            const std::string vpkPath = LocateVpk();
            if (vpkPath.empty()) {
                Log("[preview] pak01_dir.vpk not located\n");
                return false;
            }

            g_dirFile = nullptr;
            if (fopen_s(&g_dirFile, vpkPath.c_str(), "rb") != 0 || !g_dirFile) {
                g_dirFile = nullptr;
                Log("[preview] could not open %s\n", vpkPath.c_str());
                return false;
            }

            std::uint8_t header[28] = {};
            if (fread(header, 1, 12, g_dirFile) != 12) {
                Log("[preview] vpk header read failed\n");
                return false;
            }

            std::uint32_t magic = 0;
            std::uint32_t version = 0;
            memcpy(&magic, header, 4);
            memcpy(&version, header + 4, 4);
            memcpy(&g_treeSize, header + 8, 4);

            if (magic != 0x55AA1234u) {
                Log("[preview] vpk magic mismatch\n");
                return false;
            }

            std::size_t headerSize = 12;
            if (version == 2) {
                if (fread(header + 12, 1, 16, g_dirFile) != 16) {
                    Log("[preview] vpk v2 header read failed\n");
                    return false;
                }
                headerSize = 28;
            }

            g_vpkVersion = version;

            if (fseek(g_dirFile, (long)headerSize, SEEK_SET) != 0) {
                Log("[preview] vpk seek failed\n");
                return false;
            }

            std::vector<char> tree(g_treeSize);
            if (fread(tree.data(), 1, g_treeSize, g_dirFile) != g_treeSize) {
                Log("[preview] vpk tree read failed (%u bytes)\n", g_treeSize);
                return false;
            }

            ParseTree(tree);
            g_vpkReady = true;
            Log("[preview] vpk ready v%u: %zu econ textures from %s\n",
                version, g_index.size(), vpkPath.c_str());
            return true;
        }

        FILE* PartFile(std::uint16_t archive) {
            auto it = g_partFiles.find((int)archive);
            if (it != g_partFiles.end()) return it->second;

            HMODULE client = GetModuleHandleA("client.dll");
            if (!client) return nullptr;

            char modulePath[MAX_PATH] = {};
            const DWORD length = GetModuleFileNameA(client, modulePath, MAX_PATH);
            if (length == 0 || length >= MAX_PATH) return nullptr;

            std::string directory(modulePath, length);
            for (int i = 0; i < 3; i++) {
                const std::size_t pos = directory.find_last_of("\\/");
                if (pos == std::string::npos) return nullptr;
                directory.erase(pos);
            }

            char name[32] = {};
            snprintf(name, sizeof(name), "\\pak01_%03u.vpk", (unsigned)archive);

            FILE* file = nullptr;
            if (fopen_s(&file, (directory + name).c_str(), "rb") != 0) file = nullptr;
            g_partFiles[(int)archive] = file;
            return file;
        }

        bool ReadEntry(const VpkEntry& entry, std::vector<std::uint8_t>& out) {
            FILE* file = nullptr;
            long long base = 0;

            if (entry.archive == kArchiveInline) {
                file = g_dirFile;
                base = (long long)(g_vpkVersion == 1 ? 12 : 28) + (long long)g_treeSize;
            }
            else {
                file = PartFile(entry.archive);
            }

            if (!file) return false;

            out.resize(entry.length);
            if (entry.length == 0) return true;
            if (_fseeki64(file, base + (long long)entry.offset, SEEK_SET) != 0) return false;
            return fread(out.data(), 1, entry.length, file) == entry.length;
        }

        bool Lz4Decompress(const std::uint8_t* src, std::size_t srcLength,
            std::uint8_t* dst, std::size_t dstLength) {
            const std::uint8_t* ip = src;
            const std::uint8_t* iend = src + srcLength;
            std::uint8_t* op = dst;
            std::uint8_t* oend = dst + dstLength;

            while (ip < iend) {
                const std::size_t token = *ip++;
                std::size_t literalLength = token >> 4;
                if (literalLength == 15) {
                    std::uint8_t extra = 0;
                    do {
                        if (ip >= iend) return false;
                        extra = *ip++;
                        literalLength += extra;
                    } while (extra == 255);
                }

                if (ip + literalLength > iend) return false;
                if (op + literalLength > oend) return false;
                memcpy(op, ip, literalLength);
                op += literalLength;
                ip += literalLength;

                if (ip >= iend) break;
                if (ip + 2 > iend) return false;

                const std::size_t offset = (std::size_t)ip[0] | ((std::size_t)ip[1] << 8);
                ip += 2;
                if (offset == 0 || offset > (std::size_t)(op - dst)) return false;

                std::size_t matchLength = token & 15;
                if (matchLength == 15) {
                    std::uint8_t extra = 0;
                    do {
                        if (ip >= iend) return false;
                        extra = *ip++;
                        matchLength += extra;
                    } while (extra == 255);
                }
                matchLength += 4;
                if (op + matchLength > oend) return false;

                const std::uint8_t* match = op - offset;
                for (std::size_t i = 0; i < matchLength; i++) op[i] = match[i];
                op += matchLength;
            }

            return op == oend;
        }

        void Downsample(const std::vector<std::uint8_t>& bgra, int width, int height,
            std::vector<std::uint8_t>& outPixels, int& outWidth, int& outHeight) {
            const int factor = (width >= 384 && height >= 288) ? 2 : 1;
            const int outW = width / factor;
            const int outH = height / factor;
            outPixels.resize((std::size_t)outW * outH * 4);

            const int samples = factor * factor;
            for (int y = 0; y < outH; y++) {
                for (int x = 0; x < outW; x++) {
                    int r = 0, g = 0, b = 0, a = 0;
                    for (int dy = 0; dy < factor; dy++) {
                        for (int dx = 0; dx < factor; dx++) {
                            const std::size_t o =
                                ((std::size_t)(y * factor + dy) * width + (x * factor + dx)) * 4;
                            b += bgra[o + 0];
                            g += bgra[o + 1];
                            r += bgra[o + 2];
                            a += bgra[o + 3];
                        }
                    }
                    const std::size_t o = ((std::size_t)y * outW + x) * 4;
                    outPixels[o + 0] = (std::uint8_t)(r / samples);
                    outPixels[o + 1] = (std::uint8_t)(g / samples);
                    outPixels[o + 2] = (std::uint8_t)(b / samples);
                    outPixels[o + 3] = (std::uint8_t)(a / samples);
                }
            }

            outWidth = outW;
            outHeight = outH;
        }

        bool DecodePng(const std::uint8_t* data, std::size_t size, int& outWidth, int& outHeight,
            std::vector<std::uint8_t>& outBgra) {
            if (!data || size < 32) return false;
            if (data[0] != 0x89 || data[1] != 'P' || data[2] != 'N' || data[3] != 'G') return false;

            static bool comReady = false;
            if (!comReady) {
                CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
                comReady = true;
            }

            static IWICImagingFactory* factory = nullptr;
            if (!factory) {
                if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                        IID_PPV_ARGS(&factory)))) {
                    return false;
                }
            }

            HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, size);
            if (!memory) return false;

            void* dest = GlobalLock(memory);
            if (!dest) {
                GlobalFree(memory);
                return false;
            }
            memcpy(dest, data, size);
            GlobalUnlock(memory);

            IStream* stream = nullptr;
            if (FAILED(CreateStreamOnHGlobal(memory, TRUE, &stream))) {
                GlobalFree(memory);
                return false;
            }

            bool ok = false;
            IWICBitmapDecoder* decoder = nullptr;
            IWICBitmapFrameDecode* frame = nullptr;
            IWICFormatConverter* converter = nullptr;

            do {
                if (FAILED(factory->CreateDecoderFromStream(stream, nullptr,
                        WICDecodeMetadataCacheOnLoad, &decoder))) break;
                if (FAILED(decoder->GetFrame(0, &frame))) break;
                if (FAILED(factory->CreateFormatConverter(&converter))) break;
                if (FAILED(converter->Initialize(frame, GUID_WICPixelFormat32bppBGRA,
                        WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))) break;

                UINT width = 0;
                UINT height = 0;
                if (FAILED(converter->GetSize(&width, &height))) break;
                if (width == 0 || height == 0 || width > 4096 || height > 4096) break;

                outBgra.resize((std::size_t)width * height * 4);
                if (FAILED(converter->CopyPixels(nullptr, width * 4, (UINT)outBgra.size(),
                        outBgra.data()))) break;

                outWidth = (int)width;
                outHeight = (int)height;
                ok = true;
            } while (false);

            if (converter) converter->Release();
            if (frame) frame->Release();
            if (decoder) decoder->Release();
            stream->Release();
            return ok;
        }

        bool DecodePreview(const std::vector<std::uint8_t>& raw, int& outWidth, int& outHeight,
            std::vector<std::uint8_t>& outPixels) {
            if (raw.size() < 20) return false;

            std::uint32_t blockOffset = 0;
            std::uint32_t blockCount = 0;
            memcpy(&blockOffset, raw.data() + 8, 4);
            memcpy(&blockCount, raw.data() + 12, 4);

            const std::size_t tablePos = 8 + blockOffset;
            std::size_t dataOffset = 0;
            std::size_t dataSize = 0;

            for (std::uint32_t i = 0; i < blockCount; i++) {
                const std::size_t pos = tablePos + (std::size_t)i * 12;
                if (pos + 12 > raw.size()) return false;

                std::uint32_t relative = 0;
                std::uint32_t size = 0;
                memcpy(&relative, raw.data() + pos + 4, 4);
                memcpy(&size, raw.data() + pos + 8, 4);

                if (memcmp(raw.data() + pos, "DATA", 4) == 0) {
                    dataOffset = pos + 4 + relative;
                    dataSize = size;
                }
            }

            if (dataSize < 32 || dataOffset + dataSize > raw.size()) return false;

            const std::uint8_t* data = raw.data() + dataOffset;
            std::uint16_t width = 0;
            std::uint16_t height = 0;
            memcpy(&width, data + 20, 2);
            memcpy(&height, data + 22, 2);
            const std::uint8_t format = data[26];
            const std::uint8_t mipCount = data[27];

            const std::size_t dataEnd = dataOffset + dataSize;
            if (format == 16) {
                std::vector<std::uint8_t> bgra;
                int pngWidth = 0;
                int pngHeight = 0;
                if (!DecodePng(raw.data() + dataEnd, raw.size() - dataEnd, pngWidth, pngHeight, bgra)) {
                    return false;
                }

                Downsample(bgra, pngWidth, pngHeight, outPixels, outWidth, outHeight);
                return true;
            }

            if (format != 28 || mipCount == 0 || width == 0 || height == 0) return false;

            if (dataEnd + (std::size_t)mipCount * 4 > raw.size()) return false;

            std::vector<std::uint32_t> mipSizes(mipCount);
            memcpy(mipSizes.data(), raw.data() + dataEnd - (std::size_t)mipCount * 4,
                (std::size_t)mipCount * 4);

            std::size_t totalMipBytes = 0;
            for (std::uint32_t i = 0; i < mipCount; i++) totalMipBytes += mipSizes[i];
            if (dataEnd + totalMipBytes > raw.size()) return false;

            std::size_t mip0Offset = 0;
            for (int i = (int)mipCount - 1; i >= 1; i--) mip0Offset += mipSizes[i];

            const std::size_t fullSize = (std::size_t)width * height * 4;
            std::vector<std::uint8_t> bgra(fullSize);
            if (!Lz4Decompress(raw.data() + dataEnd + mip0Offset, mipSizes[0],
                    bgra.data(), fullSize)) {
                return false;
            }

            Downsample(bgra, (int)width, (int)height, outPixels, outWidth, outHeight);
            return true;
        }

        bool UploadTexture(int width, int height, const std::uint8_t* pixels,
            ID3D11Texture2D** outTexture, ID3D11ShaderResourceView** outView) {
            ID3D11Device* device = Renderer::GetDevice();
            if (!device) return false;

            D3D11_TEXTURE2D_DESC desc = {};
            desc.Width = (UINT)width;
            desc.Height = (UINT)height;
            desc.MipLevels = 1;
            desc.ArraySize = 1;
            desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
            desc.SampleDesc.Count = 1;
            desc.Usage = D3D11_USAGE_IMMUTABLE;
            desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;

            D3D11_SUBRESOURCE_DATA initial = {};
            initial.pSysMem = pixels;
            initial.SysMemPitch = (UINT)width * 4;

            ID3D11Texture2D* texture = nullptr;
            if (FAILED(device->CreateTexture2D(&desc, &initial, &texture))) return false;

            D3D11_SHADER_RESOURCE_VIEW_DESC viewDesc = {};
            viewDesc.Format = desc.Format;
            viewDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
            viewDesc.Texture2D.MipLevels = 1;

            ID3D11ShaderResourceView* view = nullptr;
            if (FAILED(device->CreateShaderResourceView(texture, &viewDesc, &view))) {
                texture->Release();
                return false;
            }

            *outTexture = texture;
            *outView = view;
            return true;
        }

        void EvictIfNeeded() {
            while (g_textures.size() > kMaxTextures) {
                auto victim = g_textures.end();
                for (auto it = g_textures.begin(); it != g_textures.end(); ++it) {
                    if (victim == g_textures.end() || it->second.lastUse < victim->second.lastUse) {
                        victim = it;
                    }
                }
                if (victim == g_textures.end()) break;

                if (victim->second.view) victim->second.view->Release();
                if (victim->second.texture) victim->second.texture->Release();
                g_textures.erase(victim);
            }
        }

        ID3D11ShaderResourceView* Load(const char* path) {
            auto cached = g_textures.find(path);
            if (cached != g_textures.end()) {
                cached->second.lastUse = g_frame;
                return cached->second.view;
            }

            if (g_uploadsThisFrame >= kMaxUploadsPerFrame) return nullptr;

            auto entry = g_index.find(path);
            if (entry == g_index.end()) {
                g_textures.emplace(path, Texture{ nullptr, nullptr, g_frame });
                return nullptr;
            }

            g_uploadsThisFrame++;

            std::vector<std::uint8_t> raw;
            if (!ReadEntry(entry->second, raw)) return nullptr;

            int width = 0;
            int height = 0;
            std::vector<std::uint8_t> pixels;
            if (!DecodePreview(raw, width, height, pixels)) {
                g_textures.emplace(path, Texture{ nullptr, nullptr, g_frame });
                return nullptr;
            }

            ID3D11Texture2D* texture = nullptr;
            ID3D11ShaderResourceView* view = nullptr;
            if (!UploadTexture(width, height, pixels.data(), &texture, &view)) {
                g_textures.emplace(path, Texture{ nullptr, nullptr, g_frame });
                return nullptr;
            }

            const Texture stored = { texture, view, g_frame };
            g_textures.emplace(path, stored);
            EvictIfNeeded();
            return view;
        }
    }

    void BeginFrame() {
        g_frame++;
        g_uploadsThisFrame = 0;
    }

    const char* PathFor(int weaponDef, int paintKit) {
        return SkinPreviewTable::Find(weaponDef, paintKit);
    }

    void* TextureFor(int weaponDef, int paintKit) {
        const char* path = SkinPreviewTable::Find(weaponDef, paintKit);
        if (!path) return nullptr;

        if (!g_vpkReady && !InitVpk()) return nullptr;

        return (void*)Load(path);
    }

    void* BaseTextureFor(int weaponDef) {
        const char* path = SkinPreviewTable::BasePath(weaponDef);
        if (!path) return nullptr;

        if (!g_vpkReady && !InitVpk()) return nullptr;

        return (void*)Load(path);
    }

    void* TextureByPath(const char* path) {
        if (!path || !path[0]) return nullptr;

        if (!g_vpkReady && !InitVpk()) return nullptr;

        return (void*)Load(path);
    }

    void Shutdown() {
        for (auto& pair : g_textures) {
            if (pair.second.view) pair.second.view->Release();
            if (pair.second.texture) pair.second.texture->Release();
        }
        g_textures.clear();

        for (auto& pair : g_partFiles) {
            if (pair.second) fclose(pair.second);
        }
        g_partFiles.clear();

        if (g_dirFile) {
            fclose(g_dirFile);
            g_dirFile = nullptr;
        }

        g_index.clear();
        g_vpkReady = false;
        g_vpkTried = false;
    }
}
