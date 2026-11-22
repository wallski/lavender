#include "pch.h"
#include "loader/Payload.h"
#include "loader/resource.h"

#include <compressapi.h>

#pragma comment(lib, "cabinet.lib")

namespace Payload {

namespace {

    struct Header {
        uint32_t magic;
        uint32_t version;
        uint32_t originalSize;
        uint32_t packedSize;
        uint32_t seed;
    };

    constexpr uint32_t kMagic = 0x4B50564Cu;
    constexpr uint32_t kVersion = 1;

    void XorStream(uint8_t* data, size_t size, uint32_t seed) {
        uint32_t s = seed ? seed : 0x12345678u;
        for (size_t i = 0; i < size; ++i) {
            s ^= s << 13;
            s ^= s >> 17;
            s ^= s << 5;
            data[i] ^= (uint8_t)(s >> 24);
        }
    }

}

bool Load(std::vector<uint8_t>& out, std::string& error) {
    out.clear();

    const HRSRC res = FindResourceA(nullptr, MAKEINTRESOURCEA(IDR_LAVENDER_PAYLOAD),
        (LPCSTR)RT_RCDATA);
    if (!res) {
        error = "This build has no embedded module";
        return false;
    }

    const DWORD resSize = SizeofResource(nullptr, res);
    const HGLOBAL loaded = LoadResource(nullptr, res);
    const void* resData = loaded ? LockResource(loaded) : nullptr;
    if (!resData || resSize < sizeof(Header)) {
        error = "Embedded module is unreadable";
        return false;
    }

    Header header{};
    memcpy(&header, resData, sizeof(header));

    if (header.magic != kMagic || header.version != kVersion) {
        error = "Embedded module format mismatch - rebuild the loader";
        return false;
    }
    if (header.packedSize == 0 || header.originalSize == 0 ||
        header.packedSize > resSize - sizeof(Header)) {
        error = "Embedded module is truncated";
        return false;
    }

    std::vector<uint8_t> packed(header.packedSize);
    memcpy(packed.data(), (const uint8_t*)resData + sizeof(Header), packed.size());
    XorStream(packed.data(), packed.size(), header.seed);

    DECOMPRESSOR_HANDLE handle = nullptr;
    if (!CreateDecompressor(COMPRESS_ALGORITHM_XPRESS_HUFF, nullptr, &handle)) {
        error = "Decompressor unavailable (" + std::to_string(GetLastError()) + ")";
        return false;
    }

    out.resize(header.originalSize);
    SIZE_T written = 0;
    const BOOL ok = Decompress(handle, packed.data(), packed.size(),
        out.data(), out.size(), &written);
    const DWORD err = ok ? 0 : GetLastError();
    CloseDecompressor(handle);

    if (!ok) {
        error = "Embedded module failed to decompress (" + std::to_string(err) + ")";
        out.clear();
        return false;
    }

    out.resize(written);
    if (out.size() < 2 || out[0] != 'M' || out[1] != 'Z') {
        error = "Embedded module is corrupt";
        out.clear();
        return false;
    }

    return true;
}

}