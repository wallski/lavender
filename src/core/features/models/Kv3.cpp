#include "pch.h"
#include "Kv3.h"
#include <cstring>

namespace Kv3 {

    namespace {

        constexpr std::uint32_t kMagicLegacy = 0x03564B56u;
        constexpr std::uint32_t kMagic1 = 0x4B563301u;
        constexpr std::uint32_t kMagic2 = 0x4B563302u;
        constexpr std::uint32_t kMagic3 = 0x4B563303u;
        constexpr std::uint32_t kMagic4 = 0x4B563304u;
        constexpr std::uint32_t kMagic5 = 0x4B563305u;

        constexpr std::size_t kMaxBuffer = 96u * 1024u * 1024u;
        constexpr std::size_t kMaxStrings = 1u << 20;
        constexpr std::size_t kMaxItems = 1u << 22;
        constexpr int kMaxDepth = 64;

        std::size_t AlignUp(std::size_t value, std::size_t alignment) {
            return (value + alignment - 1) / alignment * alignment;
        }

        struct Lane {
            const std::uint8_t* data = nullptr;
            std::size_t         pos = 0;
            std::size_t         end = 0;

            bool Take(std::size_t count, const std::uint8_t*& out) {
                if (pos > end || count > end - pos) return false;
                out = data + pos;
                pos += count;
                return true;
            }

            bool U8(std::uint8_t& out) {
                const std::uint8_t* p = nullptr;
                if (!Take(1, p)) return false;
                out = p[0];
                return true;
            }

            bool I16(std::int16_t& out) {
                const std::uint8_t* p = nullptr;
                if (!Take(2, p)) return false;
                std::memcpy(&out, p, 2);
                return true;
            }

            bool U16(std::uint16_t& out) {
                const std::uint8_t* p = nullptr;
                if (!Take(2, p)) return false;
                std::memcpy(&out, p, 2);
                return true;
            }

            bool I32(std::int32_t& out) {
                const std::uint8_t* p = nullptr;
                if (!Take(4, p)) return false;
                std::memcpy(&out, p, 4);
                return true;
            }

            bool U32(std::uint32_t& out) {
                const std::uint8_t* p = nullptr;
                if (!Take(4, p)) return false;
                std::memcpy(&out, p, 4);
                return true;
            }

            bool U64(std::uint64_t& out) {
                const std::uint8_t* p = nullptr;
                if (!Take(8, p)) return false;
                std::memcpy(&out, p, 8);
                return true;
            }

            bool F32(float& out) {
                const std::uint8_t* p = nullptr;
                if (!Take(4, p)) return false;
                std::memcpy(&out, p, 4);
                return true;
            }

            bool F64(double& out) {
                const std::uint8_t* p = nullptr;
                if (!Take(8, p)) return false;
                std::memcpy(&out, p, 8);
                return true;
            }
        };

        struct Lanes {
            Lane l1;
            Lane l2;
            Lane l4;
            Lane l8;
        };

        bool Lz4Decode(const std::uint8_t* source, std::size_t sourceSize,
            std::uint8_t* destination, std::size_t destinationSize) {
            std::size_t ip = 0;
            std::size_t op = 0;

            while (ip < sourceSize) {
                const std::uint8_t token = source[ip++];

                std::size_t literals = token >> 4;
                if (literals == 15) {
                    std::uint8_t extra = 0;
                    do {
                        if (ip >= sourceSize) return false;
                        extra = source[ip++];
                        literals += extra;
                    } while (extra == 255);
                }

                if (literals > sourceSize - ip || literals > destinationSize - op) return false;
                if (literals > 0) {
                    std::memcpy(destination + op, source + ip, literals);
                    ip += literals;
                    op += literals;
                }

                if (ip >= sourceSize) break;

                if (sourceSize - ip < 2) return false;
                const std::size_t offset = (std::size_t)source[ip] | ((std::size_t)source[ip + 1] << 8);
                ip += 2;
                if (offset == 0 || offset > op) return false;

                std::size_t matchLength = token & 0x0F;
                if (matchLength == 15) {
                    std::uint8_t extra = 0;
                    do {
                        if (ip >= sourceSize) return false;
                        extra = source[ip++];
                        matchLength += extra;
                    } while (extra == 255);
                }
                matchLength += 4;

                if (matchLength > destinationSize - op) return false;

                const std::size_t from = op - offset;
                for (std::size_t i = 0; i < matchLength; i++) {
                    destination[op + i] = destination[from + i];
                }
                op += matchLength;
            }

            return op == destinationSize;
        }

        struct Parser {
            int                                version = 0;
            std::vector<std::uint8_t>          buffer1;
            std::vector<std::uint8_t>          buffer2;
            Lanes                              aux;
            Lanes                              main;
            Lane                               types;
            Lane                               objectLengths;
            std::vector<std::string>           strings;
            std::vector<std::pair<const std::uint8_t*, std::size_t>> blobs;
            int                                depth = 0;

            std::uint8_t ReadType() {
                std::uint8_t type = 0;
                if (!types.U8(type)) return 0xFF;
                if (type & 0x80) {
                    std::uint8_t skip = 0;
                    if (!types.U8(skip)) return 0xFF;
                }
                if (version >= 3 && (type & 0x40)) {
                    std::uint8_t skip = 0;
                    if (!types.U8(skip)) return 0xFF;
                }
                return (std::uint8_t)(type & 0x3F);
            }

            bool ReadValue(std::uint8_t type, Lanes& lanes, Value& out) {
                if (depth > kMaxDepth) return false;

                switch (type) {
                case 0:
                case 1:
                    out.type = Type::Null;
                    return true;
                case 2: {
                    std::uint8_t value = 0;
                    if (!lanes.l1.U8(value)) return false;
                    out.type = Type::Bool;
                    out.boolean = value != 0;
                    return true;
                }
                case 3: {
                    std::uint64_t bits = 0;
                    if (!lanes.l8.U64(bits)) return false;
                    out.type = Type::Int;
                    std::memcpy(&out.integer, &bits, 8);
                    return true;
                }
                case 4: {
                    std::uint64_t bits = 0;
                    if (!lanes.l8.U64(bits)) return false;
                    out.type = Type::UInt;
                    std::memcpy(&out.integer, &bits, 8);
                    return true;
                }
                case 5: {
                    double value = 0.0;
                    if (!lanes.l8.F64(value)) return false;
                    out.type = Type::Double;
                    out.real = value;
                    return true;
                }
                case 6: {
                    std::int32_t index = 0;
                    if (!main.l4.I32(index)) return false;
                    out.type = Type::String;
                    if (index >= 0 && (std::size_t)index < strings.size()) {
                        out.text = strings[(std::size_t)index];
                    }
                    return true;
                }
                case 7: {
                    if (blobs.empty()) {
                        out.type = Type::Blob;
                        return true;
                    }
                    const auto blob = blobs.front();
                    blobs.erase(blobs.begin());
                    out.type = Type::Blob;
                    out.text.assign((const char*)blob.first, blob.second);
                    return true;
                }
                case 8: {
                    std::int32_t count = 0;
                    if (!main.l4.I32(count)) return false;
                    if (count < 0 || (std::size_t)count > kMaxItems) return false;
                    out.type = Type::Array;
                    out.items.resize((std::size_t)count);
                    depth++;
                    for (std::int32_t i = 0; i < count; i++) {
                        const std::uint8_t childType = ReadType();
                        if (childType == 0xFF || !ReadValue(childType, main, out.items[(std::size_t)i])) {
                            depth--;
                            return false;
                        }
                    }
                    depth--;
                    return true;
                }
                case 9: {
                    std::int32_t count = 0;
                    if (version >= 5) {
                        if (!objectLengths.I32(count)) return false;
                    }
                    else if (!main.l4.I32(count)) return false;
                    if (count < 0 || (std::size_t)count > kMaxItems) return false;
                    out.type = Type::Object;
                    out.members.resize((std::size_t)count);
                    depth++;
                    for (std::int32_t i = 0; i < count; i++) {
                        std::int32_t nameIndex = 0;
                        if (!main.l4.I32(nameIndex)) {
                            depth--;
                            return false;
                        }
                        if (nameIndex < 0 || (std::size_t)nameIndex >= strings.size()) {
                            depth--;
                            return false;
                        }
                        out.members[(std::size_t)i].first = strings[(std::size_t)nameIndex];
                        const std::uint8_t childType = ReadType();
                        if (childType == 0xFF ||
                            !ReadValue(childType, main, out.members[(std::size_t)i].second)) {
                            depth--;
                            return false;
                        }
                    }
                    depth--;
                    return true;
                }
                case 10:
                case 24:
                case 25: {
                    std::int32_t count = 0;
                    if (type == 10) {
                        if (!main.l4.I32(count)) return false;
                    }
                    else {
                        std::uint8_t byte = 0;
                        if (!main.l1.U8(byte)) return false;
                        count = byte;
                    }
                    if (count < 0 || (std::size_t)count > kMaxItems) return false;

                    const std::uint8_t childType = ReadType();
                    if (childType == 0xFF) return false;

                    Lanes& destination = type == 25 ? aux : main;
                    out.type = Type::Array;
                    out.items.resize((std::size_t)count);
                    depth++;
                    for (std::int32_t i = 0; i < count; i++) {
                        if (!ReadValue(childType, destination, out.items[(std::size_t)i])) {
                            depth--;
                            return false;
                        }
                    }
                    depth--;
                    return true;
                }
                case 11: {
                    std::int32_t value = 0;
                    if (!main.l4.I32(value)) return false;
                    out.type = Type::Int;
                    out.integer = value;
                    return true;
                }
                case 12: {
                    std::uint32_t value = 0;
                    if (!main.l4.U32(value)) return false;
                    out.type = Type::UInt;
                    out.integer = value;
                    return true;
                }
                case 13:
                    out.type = Type::Bool;
                    out.boolean = true;
                    return true;
                case 14:
                    out.type = Type::Bool;
                    out.boolean = false;
                    return true;
                case 15:
                case 16:
                    out.type = Type::Int;
                    out.integer = type == 16 ? 1 : 0;
                    return true;
                case 17:
                case 18:
                    out.type = Type::Double;
                    out.real = type == 18 ? 1.0 : 0.0;
                    return true;
                case 19: {
                    float value = 0.0f;
                    if (!lanes.l4.F32(value)) return false;
                    out.type = Type::Double;
                    out.real = value;
                    return true;
                }
                case 20: {
                    std::int16_t value = 0;
                    if (!lanes.l2.I16(value)) return false;
                    out.type = Type::Int;
                    out.integer = value;
                    return true;
                }
                case 21: {
                    std::uint16_t value = 0;
                    if (!lanes.l2.U16(value)) return false;
                    out.type = Type::Int;
                    out.integer = value;
                    return true;
                }
                case 22: {
                    std::uint8_t value = 0;
                    if (!lanes.l1.U8(value)) return false;
                    out.type = Type::Int;
                    out.integer = (long long)(std::int8_t)value;
                    return true;
                }
                case 23: {
                    std::uint8_t value = 0;
                    if (!lanes.l1.U8(value)) return false;
                    out.type = Type::Int;
                    out.integer = value;
                    return true;
                }
                case 26:
                case 27:
                    out.type = Type::Int;
                    out.integer = type == 27 ? 1 : 0;
                    return true;
                default:
                    return false;
                }
            }
        };

        bool ReadLen(const std::uint8_t* data, std::size_t size, std::size_t& position,
            std::size_t count, const std::uint8_t*& out) {
            if (position > size || count > size - position) return false;
            out = data + position;
            position += count;
            return true;
        }

        bool ReadI32(const std::uint8_t* data, std::size_t size, std::size_t& position,
            std::int32_t& out) {
            const std::uint8_t* p = nullptr;
            if (!ReadLen(data, size, position, 4, p)) return false;
            std::memcpy(&out, p, 4);
            return true;
        }

        bool ReadU16(const std::uint8_t* data, std::size_t size, std::size_t& position,
            std::uint16_t& out) {
            const std::uint8_t* p = nullptr;
            if (!ReadLen(data, size, position, 2, p)) return false;
            std::memcpy(&out, p, 2);
            return true;
        }

        bool ReadU32(const std::uint8_t* data, std::size_t size, std::size_t& position,
            std::uint32_t& out) {
            const std::uint8_t* p = nullptr;
            if (!ReadLen(data, size, position, 4, p)) return false;
            std::memcpy(&out, p, 4);
            return true;
        }

        bool Decompress(std::uint32_t method, const std::uint8_t* source, std::size_t sourceSize,
            std::vector<std::uint8_t>& destination, std::size_t uncompressedSize) {
            if (uncompressedSize > kMaxBuffer) return false;
            if (method == 0) {
                if (sourceSize > kMaxBuffer) return false;
                destination.assign(source, source + sourceSize);
                return true;
            }
            if (method != 1) return false;
            destination.resize(uncompressedSize);
            if (uncompressedSize == 0) return true;
            return Lz4Decode(source, sourceSize, destination.data(), uncompressedSize);
        }

        bool ReadStrings(Parser& parser, Lane& lane, std::size_t count) {
            if (count > kMaxStrings) return false;
            parser.strings.reserve(count);
            for (std::size_t i = 0; i < count; i++) {
                std::size_t end = lane.pos;
                while (end < lane.end && lane.data[end] != 0) end++;
                if (end >= lane.end) return false;
                parser.strings.emplace_back((const char*)lane.data + lane.pos, end - lane.pos);
                lane.pos = end + 1;
            }
            return true;
        }
    }

    const Value* Value::Find(const char* key) const {
        if (type != Type::Object) return nullptr;
        for (const auto& member : members) {
            if (member.first == key) return &member.second;
        }
        return nullptr;
    }

    const Value* Value::Find(const char* first, const char* second) const {
        const Value* found = Find(first);
        return found ? found : Find(second);
    }

    const Value* Value::At(std::size_t index) const {
        if (type != Type::Array || index >= items.size()) return nullptr;
        return &items[index];
    }

    std::size_t Value::Count() const {
        if (type == Type::Array) return items.size();
        if (type == Type::Object) return members.size();
        return 0;
    }

    bool Value::ToInt(long long& out) const {
        if (type == Type::Int || type == Type::UInt) {
            out = integer;
            return true;
        }
        if (type == Type::Double) {
            out = (long long)real;
            return true;
        }
        return false;
    }

    bool Value::ToFloat(double& out) const {
        if (type == Type::Int || type == Type::UInt) {
            out = (double)integer;
            return true;
        }
        if (type == Type::Double) {
            out = real;
            return true;
        }
        return false;
    }

    const char* Value::Text() const {
        if (type == Type::String) return text.c_str();
        return nullptr;
    }

    bool Parse(const std::uint8_t* data, std::size_t size, std::size_t offset, Value& out) {
        out = Value{};
        if (data == nullptr || offset > size || size - offset < 4) return false;

        std::size_t position = offset;
        std::uint32_t magic = 0;
        if (!ReadU32(data, size, position, magic)) return false;

        Parser parser;
        switch (magic) {
        case kMagicLegacy:
        case kMagic1:
        case kMagic2:
        case kMagic3:
        case kMagic4:
            parser.version = magic == kMagic4 ? 4 : (magic == kMagic3 ? 3 :
                (magic == kMagic2 ? 2 : (magic == kMagic1 ? 1 : 0)));
            break;
        case kMagic5:
            parser.version = 5;
            break;
        default:
            return false;
        }

        if (size - position < 16) return false;
        position += 16;

        std::uint32_t compression = 0;
        if (!ReadU32(data, size, position, compression)) return false;
        if (compression > 1) return false;

        std::uint16_t ignored16 = 0;
        std::int32_t countBytes1 = 0;
        std::int32_t countBytes2 = 0;
        std::int32_t countBytes4 = 0;
        std::int32_t countBytes8 = 0;
        std::int32_t countTypes = 0;
        std::int32_t countBlocks = 0;
        std::int32_t uncompressedTotal = 0;
        std::int32_t compressedTotal = 0;
        std::int32_t ignored32 = 0;

        if (!ReadU16(data, size, position, ignored16)) return false;
        if (!ReadU16(data, size, position, ignored16)) return false;
        if (!ReadI32(data, size, position, countBytes1)) return false;
        if (!ReadI32(data, size, position, countBytes4)) return false;
        if (!ReadI32(data, size, position, countBytes8)) return false;
        if (!ReadI32(data, size, position, countTypes)) return false;
        if (!ReadU16(data, size, position, ignored16)) return false;
        if (!ReadU16(data, size, position, ignored16)) return false;
        if (!ReadI32(data, size, position, uncompressedTotal)) return false;
        if (!ReadI32(data, size, position, compressedTotal)) return false;
        if (!ReadI32(data, size, position, countBlocks)) return false;
        if (!ReadI32(data, size, position, ignored32)) return false;

        if (parser.version >= 4) {
            if (!ReadI32(data, size, position, countBytes2)) return false;
            if (!ReadI32(data, size, position, ignored32)) return false;
        }

        std::int32_t uncompressed1 = uncompressedTotal;
        std::int32_t compressed1 = compressedTotal;
        std::int32_t uncompressed2 = 0;
        std::int32_t compressed2 = 0;
        std::int32_t laneCount1 = 0;
        std::int32_t laneCount2 = 0;
        std::int32_t laneCount4 = 0;
        std::int32_t laneCount8 = 0;
        std::int32_t objects2 = 0;

        if (parser.version >= 5) {
            if (!ReadI32(data, size, position, uncompressed1)) return false;
            if (!ReadI32(data, size, position, compressed1)) return false;
            if (!ReadI32(data, size, position, uncompressed2)) return false;
            if (!ReadI32(data, size, position, compressed2)) return false;
            if (!ReadI32(data, size, position, laneCount1)) return false;
            if (!ReadI32(data, size, position, laneCount2)) return false;
            if (!ReadI32(data, size, position, laneCount4)) return false;
            if (!ReadI32(data, size, position, laneCount8)) return false;
            if (!ReadI32(data, size, position, ignored32)) return false;
            if (!ReadI32(data, size, position, objects2)) return false;
            if (!ReadI32(data, size, position, ignored32)) return false;
            if (!ReadI32(data, size, position, ignored32)) return false;
        }
        else {
            laneCount1 = countBytes1;
            laneCount2 = countBytes2;
            laneCount4 = countBytes4;
            laneCount8 = countBytes8;
        }

        if (countBytes1 < 0 || countBytes2 < 0 || countBytes4 < 0 || countBytes8 < 0 ||
            countTypes < 0 || countBlocks < 0 ||
            uncompressed1 < 0 || compressed1 < 0 || uncompressed2 < 0 || compressed2 < 0 ||
            laneCount1 < 0 || laneCount2 < 0 || laneCount4 < 0 || laneCount8 < 0 ||
            objects2 < 0) {
            return false;
        }

        const std::size_t size1 = compression ? (std::size_t)compressed1 : (std::size_t)uncompressed1;
        const std::size_t size2 = compression ? (std::size_t)compressed2 : (std::size_t)uncompressed2;

        const std::uint8_t* payload = nullptr;
        if (!ReadLen(data, size, position, size1, payload)) return false;
        if (!Decompress(compression, payload, size1, parser.buffer1, (std::size_t)uncompressed1)) {
            return false;
        }
        if (parser.version >= 5) {
            if (!ReadLen(data, size, position, size2, payload)) return false;
            if (!Decompress(compression, payload, size2, parser.buffer2, (std::size_t)uncompressed2)) {
                return false;
            }
        }
        else {
            parser.buffer2 = parser.buffer1;
        }

        const std::size_t buffer1Size = parser.buffer1.size();
        if ((std::size_t)countBytes1 > buffer1Size) return false;

        parser.aux.l1 = Lane{ parser.buffer1.data(), 0, (std::size_t)countBytes1 };
        std::size_t offset1 = (std::size_t)countBytes1;

        if (countBytes2 > 0) {
            offset1 = AlignUp(offset1, 2);
            if (offset1 > buffer1Size || (std::size_t)countBytes2 * 2 > buffer1Size - offset1) return false;
            parser.aux.l2 = Lane{ parser.buffer1.data(), offset1, offset1 + (std::size_t)countBytes2 * 2 };
            offset1 += (std::size_t)countBytes2 * 2;
        }
        else {
            parser.aux.l2 = Lane{ parser.buffer1.data(), offset1, offset1 };
        }

        if (countBytes4 > 0) {
            offset1 = AlignUp(offset1, 4);
            if (offset1 > buffer1Size || (std::size_t)countBytes4 * 4 > buffer1Size - offset1) return false;
            parser.aux.l4 = Lane{ parser.buffer1.data(), offset1, offset1 + (std::size_t)countBytes4 * 4 };
            offset1 += (std::size_t)countBytes4 * 4;
        }
        else {
            parser.aux.l4 = Lane{ parser.buffer1.data(), offset1, offset1 };
        }

        if (countBytes8 > 0) {
            offset1 = AlignUp(offset1, 8);
            if (offset1 > buffer1Size || (std::size_t)countBytes8 * 8 > buffer1Size - offset1) return false;
            parser.aux.l8 = Lane{ parser.buffer1.data(), offset1, offset1 + (std::size_t)countBytes8 * 8 };
            offset1 += (std::size_t)countBytes8 * 8;
        }
        else {
            parser.aux.l8 = Lane{ parser.buffer1.data(), offset1, offset1 };
        }

        if (parser.version >= 5) {
            std::int32_t stringCount = 0;
            if (countBytes4 > 0) {
                if (!parser.aux.l4.I32(stringCount) || stringCount < 0) return false;
            }
            if (!ReadStrings(parser, parser.aux.l1, (std::size_t)stringCount)) return false;

            const std::size_t buffer2Size = parser.buffer2.size();
            if ((std::size_t)objects2 * 4 > buffer2Size) return false;

            parser.objectLengths = Lane{ parser.buffer2.data(), 0, (std::size_t)objects2 * 4 };
            std::size_t offset2 = (std::size_t)objects2 * 4;

            if ((std::size_t)laneCount1 > buffer2Size - offset2) return false;
            parser.main.l1 = Lane{ parser.buffer2.data(), offset2, offset2 + (std::size_t)laneCount1 };
            offset2 += (std::size_t)laneCount1;

            if (laneCount2 > 0) {
                offset2 = AlignUp(offset2, 2);
                if (offset2 > buffer2Size || (std::size_t)laneCount2 * 2 > buffer2Size - offset2) return false;
                parser.main.l2 = Lane{ parser.buffer2.data(), offset2, offset2 + (std::size_t)laneCount2 * 2 };
                offset2 += (std::size_t)laneCount2 * 2;
            }
            else {
                parser.main.l2 = Lane{ parser.buffer2.data(), offset2, offset2 };
            }

            if (laneCount4 > 0) {
                offset2 = AlignUp(offset2, 4);
                if (offset2 > buffer2Size || (std::size_t)laneCount4 * 4 > buffer2Size - offset2) return false;
                parser.main.l4 = Lane{ parser.buffer2.data(), offset2, offset2 + (std::size_t)laneCount4 * 4 };
                offset2 += (std::size_t)laneCount4 * 4;
            }
            else {
                parser.main.l4 = Lane{ parser.buffer2.data(), offset2, offset2 };
            }

            if (laneCount8 > 0) {
                offset2 = AlignUp(offset2, 8);
                if (offset2 > buffer2Size || (std::size_t)laneCount8 * 8 > buffer2Size - offset2) return false;
                parser.main.l8 = Lane{ parser.buffer2.data(), offset2, offset2 + (std::size_t)laneCount8 * 8 };
                offset2 += (std::size_t)laneCount8 * 8;
            }
            else {
                parser.main.l8 = Lane{ parser.buffer2.data(), offset2, offset2 };
            }

            if ((std::size_t)countTypes > buffer2Size - offset2) {
                parser.types = Lane{ parser.buffer2.data(), offset2, buffer2Size };
                offset2 = buffer2Size;
            }
            else {
                parser.types = Lane{ parser.buffer2.data(), offset2, offset2 + (std::size_t)countTypes };
                offset2 += (std::size_t)countTypes;
            }

            if (countBlocks > 0) {
                if (compression != 0) return false;
                if ((std::size_t)countBlocks * 4 > buffer2Size - offset2) return false;
                const std::uint8_t* lengths = parser.buffer2.data() + offset2;
                offset2 += (std::size_t)countBlocks * 4;
                if (buffer2Size - offset2 < 4) return false;
                std::uint32_t terminator = 0;
                std::memcpy(&terminator, parser.buffer2.data() + offset2, 4);
                if (terminator != 0xFFEEDD00u) return false;

                std::vector<std::int32_t> sizes((std::size_t)countBlocks);
                std::memcpy(sizes.data(), lengths, (std::size_t)countBlocks * 4);
                for (std::int32_t blobSize : sizes) {
                    if (blobSize < 0) return false;
                    if ((std::size_t)blobSize > size - position) return false;
                    parser.blobs.emplace_back(data + position, (std::size_t)blobSize);
                    position += (std::size_t)blobSize;
                }
            }
        }
        else {
            parser.main = parser.aux;

            std::int32_t stringCount = 0;
            if (countBytes4 > 0) {
                if (!parser.main.l4.I32(stringCount) || stringCount < 0) return false;
            }

            std::size_t laneEnd = parser.main.l1.end;
            if (parser.main.l2.end > laneEnd) laneEnd = parser.main.l2.end;
            if (parser.main.l4.end > laneEnd) laneEnd = parser.main.l4.end;
            if (parser.main.l8.end > laneEnd) laneEnd = parser.main.l8.end;
            if (laneEnd > buffer1Size) return false;

            const std::size_t stringsStart = AlignUp(laneEnd, 8);
            if (stringsStart > buffer1Size) return false;

            Lane stringLane{ parser.buffer1.data(), stringsStart, buffer1Size };
            if (!ReadStrings(parser, stringLane, (std::size_t)stringCount)) return false;

            const std::size_t typesStart = stringLane.pos;
            std::size_t typesEnd = typesStart;
            if ((std::size_t)countTypes <= buffer1Size - stringsStart) {
                typesEnd = stringsStart + (std::size_t)countTypes;
            }
            else {
                typesEnd = buffer1Size;
            }
            if (typesEnd < typesStart) typesEnd = typesStart;
            parser.types = Lane{ parser.buffer1.data(), typesStart, typesEnd };
        }

        const std::uint8_t rootType = parser.ReadType();
        if (rootType == 0xFF) return false;
        return parser.ReadValue(rootType, parser.main, out);
    }
}