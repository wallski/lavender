#include "pch.h"
#include "ModelPreview3D.h"
#include "Kv3.h"
#include "ModelMount.h"
#include "core/diagnostics/Log.h"
#include "render/Renderer.h"
#include <Windows.h>
#include <d3d11.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include "bcdec.h"
#include "meshoptimizer.h"

namespace ModelPreview3D {

    namespace {

        constexpr int kFinalSize = 256;
        constexpr int kRenderSize = kFinalSize * 2;
        constexpr std::size_t kMaxCache = 128;
        constexpr std::size_t kMaxPending = 12;
        constexpr std::size_t kMaxVertexBytes = 96u * 1024u * 1024u;
        constexpr std::size_t kMaxTriangles = 2000000;
        constexpr int kUploadsPerFrame = 2;
        constexpr double kPi = 3.14159265358979323846;

        struct Block {
            char        tag[4];
            std::size_t offset;
            std::size_t size;
        };

        struct InputField {
            char          semantic[32];
            int           index;
            std::uint32_t format;
            std::uint32_t offset;
        };

        struct VertexData {
            std::uint32_t      count = 0;
            std::vector<float> positions;
            std::vector<float> uvs;
        };

        struct Part {
            std::shared_ptr<VertexData> vertices;
            std::vector<std::uint32_t>  indices;
            std::string                 material;
        };

        struct TextureImage {
            int                       width = 0;
            int                       height = 0;
            std::vector<std::uint8_t> rgba;
        };

        struct Job {
            std::string path;
        };

        struct Result {
            std::string               path;
            int                       width = 0;
            int                       height = 0;
            std::vector<std::uint8_t> rgba;
        };

        struct Entry {
            ID3D11Texture2D*          texture = nullptr;
            ID3D11ShaderResourceView* view = nullptr;
            unsigned long long        lastUse = 0;
            bool                      attempted = false;
        };

        std::thread                              g_thread;
        std::mutex                               g_mutex;
        std::condition_variable                  g_signal;
        std::deque<Job>                          g_queue;
        std::unordered_set<std::string>          g_pending;
        std::vector<Result>                      g_ready;
        std::unordered_map<std::string, Entry>   g_cache;
        std::atomic<bool>                        g_running{ false };
        unsigned long long                       g_frame = 0;
        int                                      g_failures = 0;
        std::unordered_map<std::string, std::shared_ptr<const TextureImage>> g_materials;

        std::wstring Widen(const std::string& text) {
            if (text.empty()) return std::wstring();
            const int length = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, nullptr, 0);
            if (length <= 1) return std::wstring();
            std::wstring wide((std::size_t)length - 1, L'\0');
            MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, wide.data(), length);
            return wide;
        }

        bool Exists(const std::wstring& path) {
            const DWORD attributes = GetFileAttributesW(path.c_str());
            return attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_DIRECTORY);
        }

        bool ReadWholeFile(const std::wstring& path, std::vector<std::uint8_t>& out) {
            FILE* file = nullptr;
            if (_wfopen_s(&file, path.c_str(), L"rb") != 0 || !file) return false;

            bool ok = false;
            if (fseek(file, 0, SEEK_END) == 0) {
                const long length = ftell(file);
                if (length > 0 && (unsigned long)length <= 256u * 1024u * 1024u) {
                    out.resize((std::size_t)length);
                    if (fseek(file, 0, SEEK_SET) == 0 &&
                        fread(out.data(), 1, out.size(), file) == out.size()) {
                        ok = true;
                    }
                }
            }
            fclose(file);
            return ok;
        }

        std::string ToLower(std::string value) {
            for (char& c : value) {
                if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
            }
            return value;
        }

        std::wstring AssetPath(const std::wstring& root, const std::string& relative) {
            std::wstring path = root;
            path.push_back(L'\\');
            for (char c : relative) {
                path.push_back(c == '/' ? L'\\' : (wchar_t)(unsigned char)c);
            }
            return path;
        }

        bool HasTag(const Block& block, const char* tag) {
            return memcmp(block.tag, tag, 4) == 0;
        }

        bool ParseBlocks(const std::vector<std::uint8_t>& file, std::vector<Block>& blocks) {
            if (file.size() < 20) return false;

            std::uint32_t blockOffset = 0;
            std::uint32_t blockCount = 0;
            memcpy(&blockOffset, file.data() + 8, 4);
            memcpy(&blockCount, file.data() + 12, 4);
            if (blockCount > 4096) return false;

            const std::size_t table = 8 + (std::size_t)blockOffset;
            if (table > file.size()) return false;

            blocks.clear();
            blocks.reserve(blockCount);
            for (std::uint32_t i = 0; i < blockCount; i++) {
                const std::size_t position = table + (std::size_t)i * 12;
                if (position + 12 > file.size()) return false;

                Block block = {};
                memcpy(block.tag, file.data() + position, 4);

                std::uint32_t relative = 0;
                std::uint32_t size = 0;
                memcpy(&relative, file.data() + position + 4, 4);
                memcpy(&size, file.data() + position + 8, 4);

                block.offset = position + 4 + (std::size_t)relative;
                block.size = size;
                if (block.offset > file.size() || block.size > file.size() - block.offset) return false;
                blocks.push_back(block);
            }
            return true;
        }

        int FindBlock(const std::vector<Block>& blocks, const char* tag, int occurrence = 0) {
            int seen = 0;
            for (int i = 0; i < (int)blocks.size(); i++) {
                if (!HasTag(blocks[(std::size_t)i], tag)) continue;
                if (seen == occurrence) return i;
                seen++;
            }
            return -1;
        }

        const Kv3::Value* Member(const Kv3::Value* object, const char* first, const char* second = nullptr) {
            if (!object || object->type != Kv3::Type::Object) return nullptr;
            return second ? object->Find(first, second) : object->Find(first);
        }

        long long IntMember(const Kv3::Value* object, const char* first, const char* second = nullptr,
            long long fallback = 0) {
            const Kv3::Value* value = Member(object, first, second);
            long long out = 0;
            if (!value || !value->ToInt(out)) return fallback;
            return out;
        }

        bool BoolMember(const Kv3::Value* object, const char* first, const char* second = nullptr,
            bool fallback = false) {
            const Kv3::Value* value = Member(object, first, second);
            if (!value) return fallback;
            if (value->type == Kv3::Type::Bool) return value->boolean;
            long long out = 0;
            if (value->ToInt(out)) return out != 0;
            return fallback;
        }

        std::string StringMember(const Kv3::Value* object, const char* first, const char* second = nullptr) {
            const Kv3::Value* value = Member(object, first, second);
            const char* text = value ? value->Text() : nullptr;
            return text ? std::string(text) : std::string();
        }

        float HalfToFloat(std::uint16_t value) {
            const std::uint32_t sign = (std::uint32_t)(value >> 15) << 31;
            std::uint32_t exponent = (value >> 10) & 0x1F;
            std::uint32_t mantissa = value & 0x3FF;
            std::uint32_t bits = 0;

            if (exponent == 0) {
                if (mantissa == 0) {
                    bits = sign;
                }
                else {
                    exponent = 127 - 15 + 1;
                    while ((mantissa & 0x400) == 0) {
                        mantissa <<= 1;
                        exponent--;
                    }
                    mantissa &= 0x3FF;
                    bits = sign | (exponent << 23) | (mantissa << 13);
                }
            }
            else if (exponent == 0x1F) {
                bits = sign | 0x7F800000u | (mantissa << 13);
            }
            else {
                bits = sign | ((exponent + 127 - 15) << 23) | (mantissa << 13);
            }

            float out = 0.0f;
            memcpy(&out, &bits, 4);
            return out;
        }

        bool DecodeVertexBuffer(const std::uint8_t* raw, std::size_t rawSize, std::uint32_t count,
            std::uint32_t stride, std::vector<std::uint8_t>& out) {
            if (count == 0 || stride == 0 || stride > 4096) return false;
            const std::size_t wanted = (std::size_t)count * stride;
            if (wanted > kMaxVertexBytes) return false;

            if (rawSize >= wanted) {
                out.assign(raw, raw + wanted);
                return true;
            }

            out.resize(wanted);
            if (meshopt_decodeVertexBuffer(out.data(), count, stride, raw, rawSize) != 0) {
                out.clear();
                return false;
            }
            return true;
        }

        bool DecodeIndexBuffer(const std::uint8_t* raw, std::size_t rawSize, std::uint32_t count,
            std::uint32_t elementSize, bool compressed, std::vector<std::uint32_t>& out) {
            if (count == 0 || count > 32u * 1024u * 1024u) return false;
            out.clear();

            if (elementSize == 4 && rawSize == (std::size_t)count * 4) {
                out.resize(count);
                memcpy(out.data(), raw, (std::size_t)count * 4);
                return true;
            }
            if (rawSize == (std::size_t)count * 2) {
                out.resize(count);
                for (std::uint32_t i = 0; i < count; i++) {
                    std::uint16_t value = 0;
                    memcpy(&value, raw + (std::size_t)i * 2, 2);
                    out[i] = value;
                }
                return true;
            }
            if (!compressed) return false;

            out.resize(count);
            if (meshopt_decodeIndexBuffer(out.data(), count, 4, raw, rawSize) != 0) {
                out.clear();
                return false;
            }
            return true;
        }

        void ParseKvFields(const Kv3::Value* array, std::vector<InputField>& out) {
            if (!array || array->type != Kv3::Type::Array) return;
            out.reserve(array->items.size());
            for (const Kv3::Value& item : array->items) {
                InputField field = {};
                const std::string name = StringMember(&item, "m_pSemanticName");
                strncpy_s(field.semantic, sizeof(field.semantic), name.c_str(), _TRUNCATE);
                field.index = (int)IntMember(&item, "m_nSemanticIndex");
                field.format = (std::uint32_t)IntMember(&item, "m_Format", "m_nFormat");
                field.offset = (std::uint32_t)IntMember(&item, "m_nOffset");
                out.push_back(field);
            }
        }

        bool BuildVertexData(const std::vector<std::uint8_t>& buffer, std::uint32_t count,
            std::uint32_t stride, const std::vector<InputField>& fields,
            std::shared_ptr<VertexData>& out) {
            const InputField* position = nullptr;
            const InputField* texcoord = nullptr;
            for (const InputField& field : fields) {
                if (field.index != 0) continue;
                if (strcmp(field.semantic, "POSITION") == 0 && field.format == 6) position = &field;
                if (strcmp(field.semantic, "TEXCOORD") == 0) texcoord = &field;
            }
            if (!position || (std::size_t)position->offset + 12 > stride) return false;

            std::uint32_t uvSize = 0;
            if (texcoord) {
                if (texcoord->format == 16) uvSize = 8;
                else if (texcoord->format == 34 || texcoord->format == 37) uvSize = 4;
                else texcoord = nullptr;
                if (texcoord && (std::size_t)texcoord->offset + uvSize > stride) texcoord = nullptr;
            }

            if ((std::size_t)count * stride > buffer.size()) return false;

            out = std::make_shared<VertexData>();
            out->count = count;
            out->positions.resize((std::size_t)count * 3);
            out->uvs.assign((std::size_t)count * 2, 0.0f);

            const std::uint8_t* base = buffer.data();
            for (std::uint32_t i = 0; i < count; i++) {
                const std::uint8_t* source = base + (std::size_t)i * stride + position->offset;
                memcpy(&out->positions[(std::size_t)i * 3], source, 12);

                if (!texcoord) continue;
                const std::uint8_t* uv = base + (std::size_t)i * stride + texcoord->offset;
                if (texcoord->format == 16) {
                    memcpy(&out->uvs[(std::size_t)i * 2], uv, 8);
                }
                else if (texcoord->format == 34) {
                    std::uint16_t x = 0;
                    std::uint16_t y = 0;
                    memcpy(&x, uv, 2);
                    memcpy(&y, uv + 2, 2);
                    out->uvs[(std::size_t)i * 2] = HalfToFloat(x);
                    out->uvs[(std::size_t)i * 2 + 1] = HalfToFloat(y);
                }
                else {
                    std::int16_t x = 0;
                    std::int16_t y = 0;
                    memcpy(&x, uv, 2);
                    memcpy(&y, uv + 2, 2);
                    out->uvs[(std::size_t)i * 2] = (float)x / 32767.0f;
                    out->uvs[(std::size_t)i * 2 + 1] = (float)y / 32767.0f;
                }
            }
            return true;
        }

        bool ReadVbibDescriptor(const std::uint8_t* base, std::size_t size, std::size_t& position,
            bool isVertex, std::uint32_t& count, std::uint32_t& elementSize, bool& zstd,
            std::size_t& dataOffset, std::size_t& dataSize, std::vector<InputField>& fields) {
            if (position + 24 > size) return false;

            std::int32_t flags = 0;
            memcpy(&count, base + position, 4);
            memcpy(&flags, base + position + 4, 4);

            const std::size_t refA = position + 8;
            const std::size_t refB = refA + 8;

            std::uint32_t attributesOffset = 0;
            std::uint32_t attributesCount = 0;
            memcpy(&attributesOffset, base + refA, 4);
            memcpy(&attributesCount, base + refA + 4, 4);

            std::uint32_t offset = 0;
            std::int32_t totalSize = 0;
            memcpy(&offset, base + refB, 4);
            memcpy(&totalSize, base + refB + 4, 4);

            if (totalSize < 0) return false;
            elementSize = (std::uint32_t)(flags & 0x3FFFFFF);
            zstd = (flags & 0x8000000) != 0;

            dataOffset = refB + offset;
            dataSize = (std::size_t)totalSize;
            if (dataOffset > size || dataSize > size - dataOffset) return false;

            if (isVertex && attributesCount > 0) {
                if (attributesCount > 64) return false;
                const std::size_t start = refA + attributesOffset;
                if (start > size) return false;
                fields.clear();
                fields.reserve(attributesCount);
                for (std::uint32_t i = 0; i < attributesCount; i++) {
                    const std::size_t entry = start + (std::size_t)i * 56;
                    if (entry + 56 > size) return false;

                    InputField field = {};
                    memcpy(field.semantic, base + entry, 31);
                    field.semantic[31] = '\0';
                    std::int32_t semanticIndex = 0;
                    memcpy(&semanticIndex, base + entry + 32, 4);
                    memcpy(&field.format, base + entry + 36, 4);
                    memcpy(&field.offset, base + entry + 40, 4);
                    field.index = semanticIndex;
                    fields.push_back(field);
                }
            }

            position = refB + 8;
            return true;
        }

        struct VbibBuffer {
            std::uint32_t              count = 0;
            std::uint32_t              elementSize = 0;
            bool                       zstd = false;
            std::size_t                offset = 0;
            std::size_t                size = 0;
            std::vector<InputField>    fields;
        };

        bool ParseVbibBlock(const std::vector<std::uint8_t>& file, const Block& block,
            std::vector<VbibBuffer>& vertexBuffers, std::vector<VbibBuffer>& indexBuffers) {
            if (block.size < 16 || block.offset > file.size() ||
                block.size > file.size() - block.offset) {
                return false;
            }

            const std::uint8_t* base = file.data() + block.offset;
            const std::size_t size = block.size;

            std::uint32_t vertexOffset = 0;
            std::uint32_t vertexCount = 0;
            std::uint32_t indexOffset = 0;
            std::uint32_t indexCount = 0;
            memcpy(&vertexOffset, base, 4);
            memcpy(&vertexCount, base + 4, 4);
            memcpy(&indexOffset, base + 8, 4);
            memcpy(&indexCount, base + 12, 4);

            if (vertexCount > 256 || indexCount > 256) return false;
            if (vertexOffset > size || indexOffset > size) return false;

            std::size_t position = vertexOffset;
            vertexBuffers.clear();
            for (std::uint32_t i = 0; i < vertexCount; i++) {
                VbibBuffer buffer;
                bool zstd = false;
                if (!ReadVbibDescriptor(base, size, position, true, buffer.count, buffer.elementSize,
                        zstd, buffer.offset, buffer.size, buffer.fields)) {
                    return false;
                }
                buffer.zstd = zstd;
                vertexBuffers.push_back(std::move(buffer));
            }

            position = 8 + (std::size_t)indexOffset;
            indexBuffers.clear();
            for (std::uint32_t i = 0; i < indexCount; i++) {
                VbibBuffer buffer;
                bool zstd = false;
                if (!ReadVbibDescriptor(base, size, position, false, buffer.count, buffer.elementSize,
                        zstd, buffer.offset, buffer.size, buffer.fields)) {
                    return false;
                }
                buffer.zstd = zstd;
                indexBuffers.push_back(std::move(buffer));
            }
            return true;
        }

        bool AddPart(const std::vector<std::shared_ptr<VertexData>>& vertices,
            const std::vector<std::vector<std::uint32_t>>& indices, std::size_t vertexIndex,
            std::size_t indexIndex, long long start, long long count, const std::string& material,
            std::vector<Part>& parts) {
            if (vertexIndex >= vertices.size() || indexIndex >= indices.size()) return false;

            if (ToLower(material).find("outline") != std::string::npos) return false;

            const std::shared_ptr<VertexData>& data = vertices[vertexIndex];
            if (!data) return false;

            const std::vector<std::uint32_t>& source = indices[indexIndex];
            if (start < 0 || count <= 0) return false;
            if ((std::size_t)start > source.size()) return false;

            std::size_t available = source.size() - (std::size_t)start;
            if ((std::size_t)count > available) count = (long long)available;
            count -= count % 3;
            if (count < 3) return false;

            Part part;
            part.vertices = data;
            part.material = material;
            part.indices.reserve((std::size_t)count);
            for (long long i = 0; i < count; i += 3) {
                const std::uint32_t a = source[(std::size_t)start + (std::size_t)i];
                const std::uint32_t b = source[(std::size_t)start + (std::size_t)i + 1];
                const std::uint32_t c = source[(std::size_t)start + (std::size_t)i + 2];
                if (a >= data->count || b >= data->count || c >= data->count) continue;
                part.indices.push_back(a);
                part.indices.push_back(b);
                part.indices.push_back(c);
            }
            if (part.indices.empty()) return false;
            parts.push_back(std::move(part));
            return true;
        }

        bool BuildCtrlGeometry(const std::vector<std::uint8_t>& file, const std::vector<Block>& blocks,
            const Kv3::Value& control, std::vector<Part>& parts) {
            const Kv3::Value* meshes = Member(&control, "embedded_meshes", "m_embeddedMeshes");
            if (!meshes || meshes->type != Kv3::Type::Array) return false;

            for (const Kv3::Value& mesh : meshes->items) {
                const long long dataBlock = IntMember(&mesh, "m_nDataBlock", "data_block", -1);
                if (dataBlock < 0 || (std::size_t)dataBlock >= blocks.size()) continue;
                if (!HasTag(blocks[(std::size_t)dataBlock], "MDAT")) continue;

                Kv3::Value scene;
                if (!Kv3::Parse(file.data(), file.size(), blocks[(std::size_t)dataBlock].offset, scene)) {
                    continue;
                }

                const Kv3::Value* sceneObjects = Member(&scene, "m_sceneObjects");
                const Kv3::Value* sceneObject = sceneObjects ? sceneObjects->At(0) : nullptr;
                const Kv3::Value* drawCalls = sceneObject ? Member(sceneObject, "m_drawCalls") : nullptr;
                if (!drawCalls || drawCalls->type != Kv3::Type::Array) continue;

                std::vector<std::shared_ptr<VertexData>> vertices;
                std::vector<std::vector<std::uint32_t>> indices;

                const Kv3::Value* vertexDescriptors = Member(&mesh, "m_vertexBuffers", "vertex_buffers");
                const Kv3::Value* indexDescriptors = Member(&mesh, "m_indexBuffers", "index_buffers");

                if (vertexDescriptors && vertexDescriptors->type == Kv3::Type::Array &&
                    vertexDescriptors->items.size() > 0) {
                    for (const Kv3::Value& descriptor : vertexDescriptors->items) {
                        const long long blockIndex = IntMember(&descriptor, "m_nBlockIndex");
                        const long long count = IntMember(&descriptor, "m_nElementCount");
                        const long long stride = IntMember(&descriptor, "m_nElementSizeInBytes");
                        if (blockIndex < 0 || (std::size_t)blockIndex >= blocks.size()) {
                            vertices.push_back(nullptr);
                            continue;
                        }
                        const Block& block = blocks[(std::size_t)blockIndex];
                        std::vector<std::uint8_t> buffer;
                        if (!DecodeVertexBuffer(file.data() + block.offset, block.size, (std::uint32_t)count,
                                (std::uint32_t)stride, buffer)) {
                            vertices.push_back(nullptr);
                            continue;
                        }
                        std::vector<InputField> fields;
                        ParseKvFields(Member(&descriptor, "m_inputLayoutFields"), fields);

                        std::shared_ptr<VertexData> data;
                        if (!BuildVertexData(buffer, (std::uint32_t)count, (std::uint32_t)stride, fields, data)) {
                            vertices.push_back(nullptr);
                            continue;
                        }
                        vertices.push_back(std::move(data));
                    }

                    if (indexDescriptors && indexDescriptors->type == Kv3::Type::Array) {
                        for (const Kv3::Value& descriptor : indexDescriptors->items) {
                            const long long blockIndex = IntMember(&descriptor, "m_nBlockIndex");
                            const long long count = IntMember(&descriptor, "m_nElementCount");
                            const long long elementSize = IntMember(&descriptor, "m_nElementSizeInBytes");
                            const bool compressed = BoolMember(&descriptor, "m_bMeshoptCompressed", nullptr, true);
                            if (blockIndex < 0 || (std::size_t)blockIndex >= blocks.size()) {
                                indices.emplace_back();
                                continue;
                            }
                            const Block& block = blocks[(std::size_t)blockIndex];
                            std::vector<std::uint32_t> decoded;
                            if (!DecodeIndexBuffer(file.data() + block.offset, block.size, (std::uint32_t)count,
                                    (std::uint32_t)elementSize, compressed, decoded)) {
                                indices.emplace_back();
                                continue;
                            }
                            indices.push_back(std::move(decoded));
                        }
                    }
                }
                else {
                    const long long vbibIndex = IntMember(&mesh, "vbib_block", "m_nVBIBBlock", -1);
                    if (vbibIndex < 0 || (std::size_t)vbibIndex >= blocks.size()) continue;

                    std::vector<VbibBuffer> vertexBuffers;
                    std::vector<VbibBuffer> indexBuffers;
                    if (!ParseVbibBlock(file, blocks[(std::size_t)vbibIndex], vertexBuffers, indexBuffers)) {
                        continue;
                    }

                    const std::uint8_t* vbibBase = file.data() + blocks[(std::size_t)vbibIndex].offset;
                    for (const VbibBuffer& descriptor : vertexBuffers) {
                        if (descriptor.zstd || descriptor.elementSize == 0) {
                            vertices.push_back(nullptr);
                            continue;
                        }
                        std::vector<std::uint8_t> buffer;
                        if (!DecodeVertexBuffer(vbibBase + descriptor.offset, descriptor.size,
                                descriptor.count, descriptor.elementSize, buffer)) {
                            vertices.push_back(nullptr);
                            continue;
                        }
                        std::shared_ptr<VertexData> data;
                        if (!BuildVertexData(buffer, descriptor.count, descriptor.elementSize,
                                descriptor.fields, data)) {
                            vertices.push_back(nullptr);
                            continue;
                        }
                        vertices.push_back(std::move(data));
                    }

                    for (const VbibBuffer& descriptor : indexBuffers) {
                        if (descriptor.zstd) {
                            indices.emplace_back();
                            continue;
                        }
                        std::vector<std::uint32_t> decoded;
                        if (!DecodeIndexBuffer(vbibBase + descriptor.offset, descriptor.size,
                                descriptor.count, descriptor.elementSize, true, decoded)) {
                            indices.emplace_back();
                            continue;
                        }
                        indices.push_back(std::move(decoded));
                    }
                }

                if (vertices.empty() || indices.empty()) continue;

                for (const Kv3::Value& drawCall : drawCalls->items) {
                    const Kv3::Value* indexBuffer = Member(&drawCall, "m_indexBuffer");
                    long long indexIndex = 0;
                    if (indexBuffer && indexBuffer->type == Kv3::Type::Object) {
                        indexIndex = IntMember(indexBuffer, "m_hBuffer");
                    }
                    long long vertexIndex = indexIndex;
                    const Kv3::Value* drawVertices = Member(&drawCall, "m_vertexBuffers");
                    if (drawVertices && drawVertices->type == Kv3::Type::Array && drawVertices->items.size() > 0) {
                        const long long candidate = IntMember(&drawVertices->items[0], "m_hBuffer", nullptr, -1);
                        if (candidate >= 0 && (std::size_t)candidate < vertices.size() &&
                            vertices[(std::size_t)candidate]) {
                            vertexIndex = candidate;
                        }
                    }

                    if (indexIndex < 0 || vertexIndex < 0) continue;
                    if ((std::size_t)vertexIndex >= vertices.size()) continue;
                    if ((std::size_t)indexIndex >= indices.size()) continue;
                    if (!vertices[(std::size_t)vertexIndex]) continue;

                    const long long start = IntMember(&drawCall, "m_nStartIndex");
                    const long long count = IntMember(&drawCall, "m_nIndexCount");
                    const std::string material = StringMember(&drawCall, "m_material");
                    AddPart(vertices, indices, (std::size_t)vertexIndex, (std::size_t)indexIndex,
                        start, count, material, parts);

                    if (parts.size() > 256) return true;
                }
            }
            return !parts.empty();
        }

        bool BuildGeometry(const std::string& modelPath, std::vector<Part>& parts) {
            const std::wstring root = ModelMount::GameDirectory();
            if (root.empty() || modelPath.empty()) return false;

            std::wstring relative = Widen(modelPath);
            if (relative.empty()) return false;
            if (relative.size() < 2 || relative.compare(relative.size() - 2, 2, L"_c") != 0) {
                relative += L"_c";
            }

            std::wstring full = root;
            full.push_back(L'\\');
            for (wchar_t c : relative) {
                full.push_back(c == L'/' ? L'\\' : c);
            }

            std::vector<std::uint8_t> file;
            if (!ReadWholeFile(full, file)) return false;

            std::vector<Block> blocks;
            if (!ParseBlocks(file, blocks)) return false;

            const int controlIndex = FindBlock(blocks, "CTRL");
            if (controlIndex < 0) return false;

            Kv3::Value control;
            if (!Kv3::Parse(file.data(), file.size(), blocks[(std::size_t)controlIndex].offset, control)) {
                return false;
            }
            if (control.type != Kv3::Type::Object) return false;
            return BuildCtrlGeometry(file, blocks, control, parts);
        }

        bool DecodeBCn(const std::uint8_t* data, int width, int height, int blockBytes,
            void (*decode)(const void*, void*, int), std::vector<std::uint8_t>& out) {
            if (width <= 0 || height <= 0 || width > 256 || height > 256) return false;
            const int blocksX = (width + 3) / 4;
            const int blocksY = (height + 3) / 4;
            const std::size_t blockCount = (std::size_t)blocksX * (std::size_t)blocksY;
            if (blockCount > 8192) return false;

            const int paddedWidth = blocksX * 4;
            const int paddedHeight = blocksY * 4;
            std::vector<std::uint8_t> padded((std::size_t)paddedWidth * (std::size_t)paddedHeight * 4);
            for (int by = 0; by < blocksY; by++) {
                for (int bx = 0; bx < blocksX; bx++) {
                    std::uint8_t* target = padded.data() +
                        (std::size_t)by * 4 * (std::size_t)paddedWidth * 4 +
                        (std::size_t)bx * 4 * 4;
                    decode(data + ((std::size_t)by * (std::size_t)blocksX + (std::size_t)bx) * blockBytes,
                        target, paddedWidth * 4);
                }
            }

            if (paddedWidth == width && paddedHeight == height) {
                out = std::move(padded);
                return true;
            }

            out.resize((std::size_t)width * (std::size_t)height * 4);
            for (int y = 0; y < height; y++) {
                memcpy(out.data() + (std::size_t)y * (std::size_t)width * 4,
                    padded.data() + (std::size_t)y * (std::size_t)paddedWidth * 4,
                    (std::size_t)width * 4);
            }
            return true;
        }

        bool DecodeTextureFile(const std::wstring& path, std::shared_ptr<const TextureImage>& out) {
            std::vector<std::uint8_t> file;
            if (!ReadWholeFile(path, file)) return false;

            std::vector<Block> blocks;
            if (!ParseBlocks(file, blocks)) return false;

            const int dataIndex = FindBlock(blocks, "DATA");
            if (dataIndex < 0) return false;
            const Block& dataBlock = blocks[(std::size_t)dataIndex];
            if (dataBlock.size < 32) return false;

            const std::uint8_t* header = file.data() + dataBlock.offset;
            std::uint16_t width = 0;
            std::uint16_t height = 0;
            memcpy(&width, header + 20, 2);
            memcpy(&height, header + 22, 2);
            const std::uint8_t format = header[26];
            const std::uint8_t mipCount = header[27];
            if (width == 0 || height == 0 || mipCount == 0) return false;

            int blockBytes = 0;
            switch (format) {
            case 1:  blockBytes = 8; break;
            case 2:  blockBytes = 16; break;
            case 20: blockBytes = 16; break;
            case 27: blockBytes = 8; break;
            case 4:  blockBytes = 0; break;
            default: return false;
            }

            int mipWidth = width;
            int mipHeight = height;
            std::size_t payload = dataBlock.offset + dataBlock.size;
            int level = 0;
            while (level < (int)mipCount && (mipWidth > 256 || mipHeight > 256)) {
                const std::size_t levelSize = blockBytes == 0
                    ? (std::size_t)mipWidth * (std::size_t)mipHeight * 4
                    : (std::size_t)((mipWidth + 3) / 4) * (std::size_t)((mipHeight + 3) / 4) *
                        (std::size_t)blockBytes;
                if (payload > file.size() || levelSize > file.size() - payload) return false;
                payload += levelSize;
                level++;
                mipWidth = std::max(1, mipWidth / 2);
                mipHeight = std::max(1, mipHeight / 2);
            }
            if (level >= (int)mipCount) return false;

            const std::size_t pixelSize = blockBytes == 0
                ? (std::size_t)mipWidth * (std::size_t)mipHeight * 4
                : (std::size_t)((mipWidth + 3) / 4) * (std::size_t)((mipHeight + 3) / 4) *
                    (std::size_t)blockBytes;
            if (payload > file.size() || pixelSize > file.size() - payload) return false;

            const std::uint8_t* pixels = file.data() + payload;
            std::vector<std::uint8_t> rgba;

            if (format == 1) {
                if (!DecodeBCn(pixels, mipWidth, mipHeight, 8, bcdec_bc1, rgba)) return false;
                for (std::size_t i = 3; i < rgba.size(); i += 4) rgba[i] = 255;
            }
            else if (format == 2) {
                if (!DecodeBCn(pixels, mipWidth, mipHeight, 16, bcdec_bc3, rgba)) return false;
            }
            else if (format == 20) {
                if (!DecodeBCn(pixels, mipWidth, mipHeight, 16, bcdec_bc7, rgba)) return false;
            }
            else if (format == 27) {
                std::vector<std::uint8_t> gray;
                if (!DecodeBCn(pixels, mipWidth, mipHeight, 8, bcdec_bc4, gray)) return false;
                rgba.resize(gray.size());
                for (std::size_t i = 0; i < gray.size(); i += 4) {
                    rgba[i] = gray[i];
                    rgba[i + 1] = gray[i];
                    rgba[i + 2] = gray[i];
                    rgba[i + 3] = 255;
                }
            }
            else {
                if (pixelSize > (std::size_t)mipWidth * (std::size_t)mipHeight * 4) return false;
                rgba.assign(pixels, pixels + pixelSize);
            }

            auto image = std::make_shared<TextureImage>();
            image->width = mipWidth;
            image->height = mipHeight;
            image->rgba = std::move(rgba);

            const std::size_t pixelCount = (std::size_t)image->width * (std::size_t)image->height;
            if (pixelCount > 0) {
                std::size_t transparent = 0;
                for (std::size_t i = 3; i < image->rgba.size(); i += 4) {
                    if (image->rgba[i] < 128) transparent++;
                }
                if (transparent * 20 > pixelCount * 19) {
                    for (std::size_t i = 3; i < image->rgba.size(); i += 4) image->rgba[i] = 255;
                }
            }

            out = std::move(image);
            return true;
        }

        std::shared_ptr<const TextureImage> MaterialTexture(const std::string& material,
            const std::wstring& root) {
            if (material.empty()) return nullptr;

            auto cached = g_materials.find(material);
            if (cached != g_materials.end()) return cached->second;

            std::shared_ptr<const TextureImage> image;

            std::vector<std::uint8_t> file;
            if (ReadWholeFile(AssetPath(root, material) + L"_c", file)) {
                static const char* const kSkip[] = {
                    "_normal", "normal", "_metal", "metalness", "_ao", "ambientocclusion",
                    "_mask", "roughness", "_rough", "_height", "height", "_spec", "specular",
                    "_n_", "_m_", "emissive", "illum", "_glow", "_tint", "falloff",
                    "selfillum", "subsurface", "transmission", "thickness", "blood", "decal",
                    "gore", "zombie", "idmask", "layer"
                };

                const auto tryTexture = [&](const std::string& reference) -> bool {
                    if (reference.empty()) return false;
                    std::string name = reference.substr(reference.find_last_of('/') + 1);
                    const std::string lower = ToLower(name);
                    for (const char* keyword : kSkip) {
                        if (lower.find(keyword) != std::string::npos) return false;
                    }
                    const std::wstring texturePath = AssetPath(root, reference) + L"_c";
                    if (!Exists(texturePath)) return false;
                    return DecodeTextureFile(texturePath, image);
                };

                bool decoded = false;

                std::vector<Block> blocks;
                if (ParseBlocks(file, blocks)) {
                    const int dataIndex = FindBlock(blocks, "DATA");
                    if (dataIndex >= 0) {
                        Kv3::Value data;
                        if (Kv3::Parse(file.data(), file.size(), blocks[(std::size_t)dataIndex].offset, data)) {
                            const Kv3::Value* params = Member(&data, "m_textureParams");
                            if (params && params->type == Kv3::Type::Array) {
                                static const char* const kPreferred[] = {
                                    "g_tcolor", "g_tcolor1", "g_tdiffuse", "g_talbedo",
                                    "g_tbasecolor", "g_tcolor2"
                                };

                                for (const char* preferred : kPreferred) {
                                    for (const Kv3::Value& entry : params->items) {
                                        if (ToLower(StringMember(&entry, "m_name")) != preferred) continue;
                                        if (tryTexture(StringMember(&entry, "m_pValue"))) {
                                            decoded = true;
                                            break;
                                        }
                                    }
                                    if (decoded) break;
                                }

                                if (!decoded) {
                                    for (const Kv3::Value& entry : params->items) {
                                        const std::string name = ToLower(StringMember(&entry, "m_name"));
                                        if (name.find("color") == std::string::npos &&
                                            name.find("albedo") == std::string::npos &&
                                            name.find("diffuse") == std::string::npos) {
                                            continue;
                                        }
                                        if (tryTexture(StringMember(&entry, "m_pValue"))) {
                                            decoded = true;
                                            break;
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                if (!decoded) {
                    const char* scan = (const char*)file.data();
                    const char* end = scan + file.size();
                    std::vector<std::string> references;

                    while (scan < end && references.size() < 64) {
                        if ((unsigned char)*scan < 32 || (unsigned char)*scan > 126) {
                            scan++;
                            continue;
                        }
                        const char* start = scan;
                        while (scan < end && (unsigned char)*scan >= 32 && (unsigned char)*scan <= 126) scan++;
                        const std::size_t length = (std::size_t)(scan - start);
                        if (length < 8 || length > 512) continue;

                        std::string text(start, length);
                        if (text.find(".vtex") == std::string::npos) continue;
                        if (text.find('/') == std::string::npos) continue;
                        references.push_back(std::move(text));
                    }

                    for (const std::string& reference : references) {
                        if (tryTexture(reference)) break;
                    }
                }
            }

            if (g_materials.size() > 96) g_materials.clear();
            g_materials[material] = image;
            return image;
        }

        struct Camera {
            float matrix[9];
            float centerX;
            float centerZ;
            float scale;
        };

        void BuildCamera(const std::vector<Part>& parts, Camera& camera) {
            const double azimuth = 250.0 * kPi / 180.0;
            const double elevation = 10.0 * kPi / 180.0;
            const float ca = (float)cos(azimuth);
            const float sa = (float)sin(azimuth);
            const float ce = (float)cos(elevation);
            const float se = (float)sin(elevation);

            bool uprightY = false;
            {
                float minRawX = 1e30f, maxRawX = -1e30f;
                float minRawY = 1e30f, maxRawY = -1e30f;
                float minRawZ = 1e30f, maxRawZ = -1e30f;
                for (const Part& part : parts) {
                    if (!part.vertices) continue;
                    const std::vector<float>& positions = part.vertices->positions;
                    for (std::size_t i = 0; i + 2 < positions.size(); i += 3) {
                        const float x = positions[i];
                        const float y = positions[i + 1];
                        const float z = positions[i + 2];
                        if (x < minRawX) minRawX = x;
                        if (x > maxRawX) maxRawX = x;
                        if (y < minRawY) minRawY = y;
                        if (y > maxRawY) maxRawY = y;
                        if (z < minRawZ) minRawZ = z;
                        if (z > maxRawZ) maxRawZ = z;
                    }
                }
                if (minRawY <= maxRawY) {
                    const float spanX = maxRawX - minRawX;
                    const float spanY = maxRawY - minRawY;
                    const float spanZ = maxRawZ - minRawZ;
                    uprightY = spanY > 1.5f * std::max(spanX, spanZ);
                }
            }

            float m[9];
            if (uprightY) {
                const float upright[9] = {
                    ca, 0.0f, -sa,
                    ce * sa, se, ce * ca,
                    se * sa, -ce, se * ca
                };
                memcpy(m, upright, sizeof(m));
            }
            else {
                const float standard[9] = {
                    ca, -sa, 0.0f,
                    ce * sa, ce * ca, -se,
                    se * sa, se * ca, ce
                };
                memcpy(m, standard, sizeof(m));
            }
            memcpy(camera.matrix, m, sizeof(m));

            float minX = 1e30f;
            float maxX = -1e30f;
            float minZ = 1e30f;
            float maxZ = -1e30f;

            for (const Part& part : parts) {
                if (!part.vertices) continue;
                const std::vector<float>& positions = part.vertices->positions;
                for (std::size_t i = 0; i + 2 < positions.size(); i += 3) {
                    const float x = positions[i];
                    const float y = positions[i + 1];
                    const float z = positions[i + 2];
                    const float vx = m[0] * x + m[1] * y + m[2] * z;
                    const float vz = m[6] * x + m[7] * y + m[8] * z;
                    if (vx < minX) minX = vx;
                    if (vx > maxX) maxX = vx;
                    if (vz < minZ) minZ = vz;
                    if (vz > maxZ) maxZ = vz;
                }
            }

            if (minX > maxX || minZ > maxZ) {
                camera.centerX = 0.0f;
                camera.centerZ = 0.0f;
                camera.scale = 1.0f;
                return;
            }

            float extent = std::max(maxX - minX, maxZ - minZ);
            if (!(extent > 1e-3f)) extent = 1.0f;

            camera.centerX = (minX + maxX) * 0.5f;
            camera.centerZ = (minZ + maxZ) * 0.5f;
            camera.scale = (float)kRenderSize * 0.94f / extent;
        }

        void SampleTexture(const TextureImage& texture, float u, float v, float out[4]) {
            u -= floorf(u);
            v -= floorf(v);

            const int width = texture.width;
            const int height = texture.height;
            float fx = u * (float)width - 0.5f;
            float fy = v * (float)height - 0.5f;
            int x0 = (int)floorf(fx);
            int y0 = (int)floorf(fy);
            const float tx = fx - (float)x0;
            const float ty = fy - (float)y0;

            x0 = ((x0 % width) + width) % width;
            y0 = ((y0 % height) + height) % height;
            const int x1 = (x0 + 1) % width;
            const int y1 = (y0 + 1) % height;

            const std::uint8_t* row0 = texture.rgba.data() + (std::size_t)y0 * (std::size_t)width * 4;
            const std::uint8_t* row1 = texture.rgba.data() + (std::size_t)y1 * (std::size_t)width * 4;

            for (int c = 0; c < 4; c++) {
                const float a = (float)row0[(std::size_t)x0 * 4 + c] * (1.0f - tx) +
                    (float)row0[(std::size_t)x1 * 4 + c] * tx;
                const float b = (float)row1[(std::size_t)x0 * 4 + c] * (1.0f - tx) +
                    (float)row1[(std::size_t)x1 * 4 + c] * tx;
                out[c] = (a * (1.0f - ty) + b * ty) / 255.0f;
            }
        }

        bool RenderParts(const std::vector<Part>& parts, const std::wstring& root,
            std::vector<std::uint8_t>& rgba) {
            Camera camera = {};
            BuildCamera(parts, camera);
            if (!(camera.scale > 0.0f)) return false;

            const int size = kRenderSize;
            std::vector<float> color((std::size_t)size * size * 4, 0.0f);
            std::vector<float> depth((std::size_t)size * size, 1e30f);

            static const float kLightX = -0.4780914f;
            static const float kLightY = -0.6374552f;
            static const float kLightZ = 0.6045821f;

            std::unordered_map<std::string, std::shared_ptr<const TextureImage>> textures;
            std::size_t triangles = 0;

            for (const Part& part : parts) {
                if (!part.vertices || part.indices.size() < 3) continue;
                if (triangles > kMaxTriangles) break;

                std::shared_ptr<const TextureImage> texture;
                auto found = textures.find(part.material);
                if (found != textures.end()) {
                    texture = found->second;
                }
                else {
                    texture = MaterialTexture(part.material, root);
                    textures[part.material] = texture;
                }

                const std::vector<float>& positions = part.vertices->positions;
                const std::vector<float>& uvs = part.vertices->uvs;
                const float* m = camera.matrix;

                for (std::size_t i = 0; i + 2 < part.indices.size(); i += 3) {
                    const std::uint32_t ia = part.indices[i];
                    const std::uint32_t ib = part.indices[i + 1];
                    const std::uint32_t ic = part.indices[i + 2];

                    const float ax = positions[(std::size_t)ia * 3];
                    const float ay = positions[(std::size_t)ia * 3 + 1];
                    const float az = positions[(std::size_t)ia * 3 + 2];
                    const float bx = positions[(std::size_t)ib * 3];
                    const float by = positions[(std::size_t)ib * 3 + 1];
                    const float bz = positions[(std::size_t)ib * 3 + 2];
                    const float cx = positions[(std::size_t)ic * 3];
                    const float cy = positions[(std::size_t)ic * 3 + 1];
                    const float cz = positions[(std::size_t)ic * 3 + 2];

                    const float nx = (by - ay) * (cz - az) - (bz - az) * (cy - ay);
                    const float ny = (bz - az) * (cx - ax) - (bx - ax) * (cz - az);
                    const float nz = (bx - ax) * (cy - ay) - (by - ay) * (cx - ax);
                    const float nlength = sqrtf(nx * nx + ny * ny + nz * nz);
                    if (!(nlength > 1e-12f)) continue;

                    float normalX = nx / nlength;
                    float normalY = ny / nlength;
                    float normalZ = nz / nlength;
                    if (normalY < 0.0f) {
                        normalX = -normalX;
                        normalY = -normalY;
                        normalZ = -normalZ;
                    }

                    float dot = normalX * -kLightX + normalY * -kLightY + normalZ * -kLightZ;
                    if (dot < 0.0f) dot = 0.0f;
                    if (dot > 1.0f) dot = 1.0f;
                    const float shade = 0.40f + 0.60f * dot;

                    const float vax = m[0] * ax + m[1] * ay + m[2] * az;
                    const float vaz = m[6] * ax + m[7] * ay + m[8] * az;
                    const float vay = m[3] * ax + m[4] * ay + m[5] * az;
                    const float vbx = m[0] * bx + m[1] * by + m[2] * bz;
                    const float vbz = m[6] * bx + m[7] * by + m[8] * bz;
                    const float vby = m[3] * bx + m[4] * by + m[5] * bz;
                    const float vcx = m[0] * cx + m[1] * cy + m[2] * cz;
                    const float vcz = m[6] * cx + m[7] * cy + m[8] * cz;
                    const float vcy = m[3] * cx + m[4] * cy + m[5] * cz;

                    const float half = (float)size * 0.5f;
                    const float x0 = (vax - camera.centerX) * camera.scale + half;
                    const float y0 = -(vaz - camera.centerZ) * camera.scale + half;
                    const float x1 = (vbx - camera.centerX) * camera.scale + half;
                    const float y1 = -(vbz - camera.centerZ) * camera.scale + half;
                    const float x2 = (vcx - camera.centerX) * camera.scale + half;
                    const float y2 = -(vcz - camera.centerZ) * camera.scale + half;

                    const float area = (x1 - x0) * (y2 - y0) - (x2 - x0) * (y1 - y0);
                    if (fabsf(area) < 1e-9f) continue;

                    int minX = (int)floorf(std::min(x0, std::min(x1, x2)));
                    int maxX = (int)ceilf(std::max(x0, std::max(x1, x2)));
                    int minY = (int)floorf(std::min(y0, std::min(y1, y2)));
                    int maxY = (int)ceilf(std::max(y0, std::max(y1, y2)));
                    if (minX < 0) minX = 0;
                    if (minY < 0) minY = 0;
                    if (maxX > size - 1) maxX = size - 1;
                    if (maxY > size - 1) maxY = size - 1;
                    if (maxX < minX || maxY < minY) continue;

                    const float inverse = 1.0f / area;
                    for (int y = minY; y <= maxY; y++) {
                        const float py = (float)y + 0.5f;
                        for (int x = minX; x <= maxX; x++) {
                            const float px = (float)x + 0.5f;
                            const float w0 = ((x1 - px) * (y2 - py) - (x2 - px) * (y1 - py)) * inverse;
                            const float w1 = ((x2 - px) * (y0 - py) - (x0 - px) * (y2 - py)) * inverse;
                            const float w2 = 1.0f - w0 - w1;
                            if (w0 < 0.0f || w1 < 0.0f || w2 < 0.0f) continue;

                            const std::size_t pixel = (std::size_t)y * (std::size_t)size + (std::size_t)x;
                            const float z = w0 * vay + w1 * vby + w2 * vcy;
                            if (z >= depth[pixel]) continue;

                            float texel[4] = { 0.55f, 0.58f, 0.62f, 1.0f };
                            if (texture) {
                                const float u = w0 * uvs[(std::size_t)ia * 2] +
                                    w1 * uvs[(std::size_t)ib * 2] + w2 * uvs[(std::size_t)ic * 2];
                                const float v = w0 * uvs[(std::size_t)ia * 2 + 1] +
                                    w1 * uvs[(std::size_t)ib * 2 + 1] + w2 * uvs[(std::size_t)ic * 2 + 1];
                                SampleTexture(*texture, u, v, texel);
                            }
                            if (texel[3] < 0.30f) continue;

                            depth[pixel] = z;
                            color[pixel * 4] = texel[0] * shade;
                            color[pixel * 4 + 1] = texel[1] * shade;
                            color[pixel * 4 + 2] = texel[2] * shade;
                            color[pixel * 4 + 3] = texel[3];
                        }
                    }
                    triangles++;
                }
            }

            rgba.assign((std::size_t)kFinalSize * kFinalSize * 4, 0);
            std::size_t covered = 0;
            for (int y = 0; y < kFinalSize; y++) {
                for (int x = 0; x < kFinalSize; x++) {
                    float sum[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
                    for (int sy = 0; sy < 2; sy++) {
                        for (int sx = 0; sx < 2; sx++) {
                            const int sourceY = y * 2 + sy;
                            const int sourceX = x * 2 + sx;
                            const std::size_t index = ((std::size_t)sourceY * size + sourceX) * 4;
                            for (int c = 0; c < 4; c++) sum[c] += color[index + c];
                        }
                    }

                    const std::size_t index = ((std::size_t)y * kFinalSize + x) * 4;
                    for (int c = 0; c < 4; c++) {
                        float value = sum[c] * 0.25f;
                        if (!(value > 0.0f)) value = 0.0f;
                        if (value > 1.0f) value = 1.0f;
                        rgba[index + c] = (std::uint8_t)(value * 255.0f + 0.5f);
                    }
                    if (rgba[index + 3] > 0) covered++;
                }
            }
            return covered > 0;
        }

        void Generate(const std::string& path, Result& result) {
            result.path = path;

            std::vector<Part> parts;
            if (!BuildGeometry(path, parts)) return;

            std::size_t triangles = 0;
            for (const Part& part : parts) triangles += part.indices.size() / 3;
            if (triangles == 0 || triangles > kMaxTriangles) return;

            const std::wstring root = ModelMount::GameDirectory();
            if (root.empty()) return;

            std::vector<std::uint8_t> pixels;
            if (!RenderParts(parts, root, pixels)) return;

            result.width = kFinalSize;
            result.height = kFinalSize;
            result.rgba = std::move(pixels);
        }

        void Worker() {
            for (;;) {
                Job job;
                {
                    std::unique_lock<std::mutex> lock(g_mutex);
                    g_signal.wait(lock, []() { return !g_running || !g_queue.empty(); });
                    if (!g_running) return;
                    job = std::move(g_queue.back());
                    g_queue.pop_back();
                }

                Result result;
                bool ok = false;
                try {
                    Generate(job.path, result);
                    ok = !result.rgba.empty();
                }
                catch (...) {
                    ok = false;
                }

                {
                    std::lock_guard<std::mutex> lock(g_mutex);
                    g_pending.erase(job.path);
                    if (!g_running) return;
                    if (ok) {
                        g_ready.push_back(std::move(result));
                    }
                    else if (g_failures < 12) {
                        g_failures++;
                        LogFile("[models] preview could not render %s\n", job.path.c_str());
                    }
                }
            }
        }

        void ReleaseEntry(Entry& entry) {
            if (entry.view) entry.view->Release();
            if (entry.texture) entry.texture->Release();
            entry.view = nullptr;
            entry.texture = nullptr;
        }

        bool Upload(const Result& result, ID3D11Texture2D** texture,
            ID3D11ShaderResourceView** view) {
            ID3D11Device* device = Renderer::GetDevice();
            if (!device || result.width <= 0 || result.height <= 0) return false;
            if (result.rgba.size() < (std::size_t)result.width * (std::size_t)result.height * 4) return false;

            D3D11_TEXTURE2D_DESC description = {};
            description.Width = (UINT)result.width;
            description.Height = (UINT)result.height;
            description.MipLevels = 1;
            description.ArraySize = 1;
            description.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
            description.SampleDesc.Count = 1;
            description.Usage = D3D11_USAGE_IMMUTABLE;
            description.BindFlags = D3D11_BIND_SHADER_RESOURCE;

            D3D11_SUBRESOURCE_DATA initial = {};
            initial.pSysMem = result.rgba.data();
            initial.SysMemPitch = (UINT)result.width * 4;

            ID3D11Texture2D* created = nullptr;
            if (FAILED(device->CreateTexture2D(&description, &initial, &created))) return false;

            D3D11_SHADER_RESOURCE_VIEW_DESC viewDescription = {};
            viewDescription.Format = description.Format;
            viewDescription.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
            viewDescription.Texture2D.MipLevels = 1;

            ID3D11ShaderResourceView* createdView = nullptr;
            if (FAILED(device->CreateShaderResourceView(created, &viewDescription, &createdView))) {
                created->Release();
                return false;
            }

            *texture = created;
            *view = createdView;
            return true;
        }
    }

    void Initialize() {
        if (g_running) return;
        g_running = true;
        g_failures = 0;
        try {
            g_thread = std::thread(Worker);
        }
        catch (...) {
            g_running = false;
            LogFile("[models] 3d preview worker unavailable\n");
            return;
        }
        Log("[models] 3d preview worker started\n");
    }

    void Shutdown() {
        if (!g_running) return;

        {
            std::lock_guard<std::mutex> lock(g_mutex);
            g_running = false;
            g_signal.notify_all();
        }

        if (g_thread.joinable()) g_thread.join();

        for (auto& item : g_cache) ReleaseEntry(item.second);
        g_cache.clear();
        g_pending.clear();
        g_queue.clear();
        g_ready.clear();
        g_materials.clear();
        Log("[models] 3d preview worker stopped\n");
    }

    void BeginFrame() {
        if (!g_running) return;

        std::vector<Result> ready;
        {
            std::lock_guard<std::mutex> lock(g_mutex);
            if (g_ready.empty()) {
                g_frame++;
                return;
            }
            const std::size_t take = std::min<std::size_t>(g_ready.size(), kUploadsPerFrame);
            ready.reserve(take);
            for (std::size_t i = 0; i < take; i++) {
                ready.push_back(std::move(g_ready[i]));
            }
            g_ready.erase(g_ready.begin(), g_ready.begin() + (std::ptrdiff_t)take);
        }

        for (const Result& result : ready) {
            Entry entry;
            entry.attempted = true;
            entry.lastUse = g_frame;
            if (!Upload(result, &entry.texture, &entry.view)) {
                ReleaseEntry(entry);
            }

            auto existing = g_cache.find(result.path);
            if (existing != g_cache.end()) {
                ReleaseEntry(existing->second);
                existing->second = entry;
            }
            else {
                g_cache.emplace(result.path, entry);
            }
        }

        while (g_cache.size() > kMaxCache) {
            auto victim = g_cache.end();
            for (auto it = g_cache.begin(); it != g_cache.end(); ++it) {
                if (!it->second.view) continue;
                if (victim == g_cache.end() || it->second.lastUse < victim->second.lastUse) {
                    victim = it;
                }
            }
            if (victim == g_cache.end()) break;
            ReleaseEntry(victim->second);
            g_cache.erase(victim);
        }

        g_frame++;
    }

    void* TextureFor(const char* modelPath) {
        if (!g_running || !modelPath || modelPath[0] == '\0') return nullptr;

        const std::string path(modelPath);

        std::lock_guard<std::mutex> lock(g_mutex);
        auto found = g_cache.find(path);
        if (found != g_cache.end()) {
            found->second.lastUse = g_frame;
            return found->second.view;
        }

        if (g_pending.size() < kMaxPending && g_pending.find(path) == g_pending.end()) {
            g_pending.insert(path);
            g_queue.push_back(Job{ path });
            g_signal.notify_one();
        }
        return nullptr;
    }
}