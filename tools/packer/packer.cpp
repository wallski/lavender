#include <windows.h>
#include <compressapi.h>
#include <cstdio>
#include <cstdint>
#include <vector>
#include <string>

#pragma comment(lib, "cabinet.lib")

namespace {

    struct PayloadHeader {
        uint32_t magic;
        uint32_t version;
        uint32_t originalSize;
        uint32_t packedSize;
        uint32_t seed;
    };

    constexpr uint32_t kMagic = 0x4B50564Cu;
    constexpr uint32_t kVersion = 1;

    uint32_t SeedFor(uint32_t size) {
        return (size * 2654435761u) ^ 0x9E3779B9u;
    }

    void XorStream(uint8_t* data, size_t size, uint32_t seed) {
        uint32_t s = seed ? seed : 0x12345678u;
        for (size_t i = 0; i < size; ++i) {
            s ^= s << 13;
            s ^= s >> 17;
            s ^= s << 5;
            data[i] ^= (uint8_t)(s >> 24);
        }
    }

    bool ReadFileBytes(const char* path, std::vector<uint8_t>& out) {
        FILE* f = nullptr;
        if (fopen_s(&f, path, "rb") != 0 || !f) return false;
        fseek(f, 0, SEEK_END);
        const long len = ftell(f);
        if (len <= 0) { fclose(f); return false; }
        out.resize((size_t)len);
        fseek(f, 0, SEEK_SET);
        const size_t got = fread(out.data(), 1, out.size(), f);
        fclose(f);
        return got == out.size();
    }

    bool CompressBlock(const std::vector<uint8_t>& in, std::vector<uint8_t>& out) {
        COMPRESSOR_HANDLE handle = nullptr;
        if (!CreateCompressor(COMPRESS_ALGORITHM_XPRESS_HUFF, nullptr, &handle)) {
            fprintf(stderr, "packer: CreateCompressor failed (%lu)\n", GetLastError());
            return false;
        }

        SIZE_T needed = 0;
        Compress(handle, in.data(), in.size(), nullptr, 0, &needed);
        if (needed == 0) {
            fprintf(stderr, "packer: compress sizing failed (%lu)\n", GetLastError());
            CloseCompressor(handle);
            return false;
        }

        out.resize(needed);
        SIZE_T written = 0;
        const BOOL ok = Compress(handle, in.data(), in.size(), out.data(), out.size(), &written);
        const DWORD err = ok ? 0 : GetLastError();
        CloseCompressor(handle);

        if (!ok) {
            fprintf(stderr, "packer: Compress failed (%lu)\n", err);
            return false;
        }

        out.resize(written);
        return true;
    }

}

int main(int argc, char** argv) {
    if (argc < 3) {
        fprintf(stderr, "usage: packer <input.dll> <output.bin>\n");
        return 1;
    }

    std::vector<uint8_t> raw;
    if (!ReadFileBytes(argv[1], raw)) {
        fprintf(stderr, "packer: cannot read %s\n", argv[1]);
        return 1;
    }

    if (raw.size() < 2 || raw[0] != 'M' || raw[1] != 'Z') {
        fprintf(stderr, "packer: %s is not a PE image\n", argv[1]);
        return 1;
    }

    std::vector<uint8_t> packed;
    if (!CompressBlock(raw, packed)) return 1;

    if (packed.size() >= raw.size()) {
        fprintf(stderr, "packer: compression did not help, refusing\n");
        return 1;
    }

    PayloadHeader header{};
    header.magic = kMagic;
    header.version = kVersion;
    header.originalSize = (uint32_t)raw.size();
    header.packedSize = (uint32_t)packed.size();
    header.seed = SeedFor(header.originalSize);

    XorStream(packed.data(), packed.size(), header.seed);

    FILE* f = nullptr;
    if (fopen_s(&f, argv[2], "wb") != 0 || !f) {
        fprintf(stderr, "packer: cannot write %s\n", argv[2]);
        return 1;
    }
    fwrite(&header, sizeof(header), 1, f);
    fwrite(packed.data(), 1, packed.size(), f);
    fclose(f);

    printf("packer: %llu -> %llu bytes (%.1f%%)\n",
        (unsigned long long)raw.size(),
        (unsigned long long)(packed.size() + sizeof(header)),
        100.0 * (double)(packed.size() + sizeof(header)) / (double)raw.size());
    return 0;
}