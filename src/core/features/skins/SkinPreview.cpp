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

        void DecodeBlockColors(const std::uint8_t* block, std::uint8_t pixels[4][4][4]) {
            std::uint16_t c0 = 0;
            std::uint16_t c1 = 0;
            std::uint32_t bits = 0;
            memcpy(&c0, block, 2);
            memcpy(&c1, block + 2, 2);
            memcpy(&bits, block + 4, 4);

            auto expand = [](std::uint16_t color, int out[3]) {
                const int r = (color >> 11) & 0x1F;
                const int g = (color >> 5) & 0x3F;
                const int b = color & 0x1F;
                out[0] = (r << 3) | (r >> 2);
                out[1] = (g << 2) | (g >> 4);
                out[2] = (b << 3) | (b >> 2);
            };

            int palette[4][3];
            expand(c0, palette[0]);
            expand(c1, palette[1]);
            if (c0 > c1) {
                for (int i = 0; i < 3; i++) {
                    palette[2][i] = (2 * palette[0][i] + palette[1][i]) / 3;
                    palette[3][i] = (palette[0][i] + 2 * palette[1][i]) / 3;
                }
            }
            else {
                for (int i = 0; i < 3; i++) {
                    palette[2][i] = (palette[0][i] + palette[1][i]) / 2;
                    palette[3][i] = 0;
                }
            }

            for (int y = 0; y < 4; y++) {
                for (int x = 0; x < 4; x++) {
                    const int index = (bits >> (2 * (y * 4 + x))) & 3;
                    pixels[y][x][0] = (std::uint8_t)palette[index][0];
                    pixels[y][x][1] = (std::uint8_t)palette[index][1];
                    pixels[y][x][2] = (std::uint8_t)palette[index][2];
                    pixels[y][x][3] = 255;
                }
            }
        }

        void DecodeBlockAlpha(const std::uint8_t* block, std::uint8_t pixels[4][4][4]) {
            const int a0 = block[8];
            const int a1 = block[9];
            std::uint64_t bits = 0;
            for (int i = 0; i < 6; i++) {
                bits |= (std::uint64_t)block[10 + i] << (8 * i);
            }

            int palette[8];
            palette[0] = a0;
            palette[1] = a1;
            if (a0 > a1) {
                for (int i = 1; i < 7; i++) palette[i + 1] = ((7 - i) * a0 + i * a1) / 7;
            }
            else {
                for (int i = 1; i < 5; i++) palette[i + 1] = ((5 - i) * a0 + i * a1) / 5;
                palette[6] = 0;
                palette[7] = 255;
            }

            for (int y = 0; y < 4; y++) {
                for (int x = 0; x < 4; x++) {
                    pixels[y][x][3] = (std::uint8_t)palette[(bits >> (3 * (y * 4 + x))) & 7];
                }
            }
        }

        ID3D11ShaderResourceView* LoadLoose(const char* path) {
            auto cached = g_textures.find(path);
            if (cached != g_textures.end()) {
                if (cached->second.view != nullptr || g_frame - cached->second.lastUse < 240) {
                    cached->second.lastUse = g_frame;
                    return cached->second.view;
                }
                g_textures.erase(cached);
            }

            if (g_uploadsThisFrame >= kMaxUploadsPerFrame) return nullptr;

            const int wideLength = MultiByteToWideChar(CP_UTF8, 0, path, -1, nullptr, 0);
            if (wideLength <= 1) return nullptr;

            std::wstring wide((std::size_t)wideLength - 1, L'\0');
            MultiByteToWideChar(CP_UTF8, 0, path, -1, wide.data(), wideLength);

            FILE* file = nullptr;
            if (_wfopen_s(&file, wide.c_str(), L"rb") != 0 || !file) return nullptr;

            auto fail = [&]() -> ID3D11ShaderResourceView* {
                if (file) {
                    fclose(file);
                    file = nullptr;
                }
                g_textures.emplace(path, Texture{ nullptr, nullptr, g_frame });
                return nullptr;
            };

            std::uint8_t header[65536];
            const std::size_t got = fread(header, 1, sizeof(header), file);
            if (got < 64) return fail();

            std::uint32_t blockOffset = 0;
            std::uint32_t blockCount = 0;
            memcpy(&blockOffset, header + 8, 4);
            memcpy(&blockCount, header + 12, 4);
            if (blockOffset > 4096 || blockCount == 0 || blockCount > 64) return fail();

            const std::size_t table = 8 + blockOffset;
            std::size_t dataOffset = 0;
            std::size_t dataSize = 0;
            for (std::uint32_t i = 0; i < blockCount; i++) {
                const std::size_t pos = table + (std::size_t)i * 12;
                if (pos + 12 > got) break;
                if (memcmp(header + pos, "DATA", 4) != 0) continue;

                std::uint32_t relative = 0;
                std::uint32_t size = 0;
                memcpy(&relative, header + pos + 4, 4);
                memcpy(&size, header + pos + 8, 4);
                dataOffset = pos + 4 + relative;
                dataSize = size;
            }

            if (dataSize < 32 || dataOffset + 32 > got) return fail();

            const std::uint8_t* data = header + dataOffset;
            std::uint16_t width = 0;
            std::uint16_t height = 0;
            memcpy(&width, data + 20, 2);
            memcpy(&height, data + 22, 2);
            const std::uint8_t format = data[26];

            if ((format != 1 && format != 20) || width == 0 || height == 0) return fail();

            const std::size_t blockBytes = format == 1 ? 8 : 16;
            const int blockWidth = (width + 3) / 4;
            const int blockHeight = (height + 3) / 4;
            const std::size_t rowBytes = (std::size_t)blockWidth * blockBytes;
            const std::size_t pixelOffset = dataOffset + dataSize;

            fseek(file, 0, SEEK_END);
            const long fileSize = ftell(file);
            if (fileSize <= 0 ||
                (std::size_t)fileSize < pixelOffset + rowBytes * (std::size_t)blockHeight) {
                return fail();
            }

            const int maxSize = 256;
            int targetWidth = width;
            int targetHeight = height;
            if (targetWidth > maxSize || targetHeight > maxSize) {
                if (width >= height) {
                    targetWidth = maxSize;
                    targetHeight = (int)((long long)height * maxSize / width);
                }
                else {
                    targetHeight = maxSize;
                    targetWidth = (int)((long long)width * maxSize / height);
                }
                if (targetWidth < 1) targetWidth = 1;
                if (targetHeight < 1) targetHeight = 1;
            }

            std::vector<std::uint32_t> pixels((std::size_t)targetWidth * (std::size_t)targetHeight);
            std::vector<std::uint8_t> row(rowBytes);
            std::uint8_t blockPixels[4][4][4];

            int loadedBlockRow = -1;
            for (int y = 0; y < targetHeight; y++) {
                const int sourceY = (int)((long long)y * height / targetHeight);
                const int blockY = sourceY / 4;
                if (blockY != loadedBlockRow) {
                    const long long offset = (long long)pixelOffset + (long long)blockY * (long long)rowBytes;
                    if (fseek(file, (long)offset, SEEK_SET) != 0 ||
                        fread(row.data(), 1, rowBytes, file) != rowBytes) {
                        return fail();
                    }
                    loadedBlockRow = blockY;
                }

                for (int x = 0; x < targetWidth; x++) {
                    const int sourceX = (int)((long long)x * width / targetWidth);
                    const std::uint8_t* block =
                        row.data() + (std::size_t)(sourceX / 4) * blockBytes;

                    DecodeBlockColors(block, blockPixels);
                    if (format == 20) DecodeBlockAlpha(block, blockPixels);

                    const std::uint8_t* texel = blockPixels[sourceY % 4][sourceX % 4];
                    pixels[(std::size_t)y * (std::size_t)targetWidth + (std::size_t)x] =
                        ((std::uint32_t)texel[3] << 24) | ((std::uint32_t)texel[2] << 16) |
                        ((std::uint32_t)texel[1] << 8) | (std::uint32_t)texel[0];
                }
            }

            fclose(file);
            file = nullptr;

            ID3D11Device* device = Renderer::GetDevice();
            if (!device) return fail();

            g_uploadsThisFrame++;

            D3D11_TEXTURE2D_DESC desc = {};
            desc.Width = (UINT)targetWidth;
            desc.Height = (UINT)targetHeight;
            desc.MipLevels = 1;
            desc.ArraySize = 1;
            desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
            desc.SampleDesc.Count = 1;
            desc.Usage = D3D11_USAGE_IMMUTABLE;
            desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;

            D3D11_SUBRESOURCE_DATA initial = {};
            initial.pSysMem = pixels.data();
            initial.SysMemPitch = (UINT)targetWidth * 4;

            ID3D11Texture2D* texture = nullptr;
            if (FAILED(device->CreateTexture2D(&desc, &initial, &texture))) return fail();

            D3D11_SHADER_RESOURCE_VIEW_DESC viewDesc = {};
            viewDesc.Format = desc.Format;
            viewDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
            viewDesc.Texture2D.MipLevels = 1;

            ID3D11ShaderResourceView* view = nullptr;
            if (FAILED(device->CreateShaderResourceView(texture, &viewDesc, &view))) {
                texture->Release();
                return fail();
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

    void* TextureFromFile(const char* path) {
        if (!path || !path[0]) return nullptr;
        return (void*)LoadLoose(path);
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
