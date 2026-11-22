#include "pch.h"
#include "loader/Injector.h"

#include <tlhelp32.h>
#include <unordered_map>
#include <string>
#include <cstdlib>

namespace Injector {

namespace {

    struct RemoteContext {
        void* rtlAddFunctionTable;
        void* pdata;
        uint32_t pdataCount;
        uint32_t reserved;
        void* imageBase;
        void* entryPoint;
        void* tlsAlloc;
        void* tlsSetValue;
        void* addressOfIndex;
        void* tlsBlock;
        void* callbacks;
        void* loaderParams;
    };

    struct LoadLibContext {
        void* ldrLoadDll;
        void* unicodeString;
        void* outHandle;
    };

    struct ModuleEntry {
        std::wstring name;
        uintptr_t base;
    };

#pragma optimize("", off)
#pragma runtime_checks("", off)

    __declspec(noinline) BOOL RemoteEntry(RemoteContext* ctx) {
        if (ctx->rtlAddFunctionTable != nullptr && ctx->pdata != nullptr && ctx->pdataCount != 0) {
            ((unsigned char(*)(void*, unsigned long, void*))ctx->rtlAddFunctionTable)(
                ctx->pdata, ctx->pdataCount, ctx->imageBase);
        }

        if (ctx->tlsAlloc != nullptr && ctx->tlsSetValue != nullptr &&
            ctx->addressOfIndex != nullptr && ctx->tlsBlock != nullptr) {
            const unsigned long index = ((unsigned long(*)(void))ctx->tlsAlloc)();
            if (index != 0xFFFFFFFFul) {
                *(unsigned long*)ctx->addressOfIndex = index;
                ((int(*)(unsigned long, void*))ctx->tlsSetValue)(index, ctx->tlsBlock);
            }
        }

        if (ctx->callbacks != nullptr) {
            void** cursor = (void**)ctx->callbacks;
            while (*cursor != nullptr) {
                ((BOOL(*)(void*, unsigned long, void*))(*cursor))(ctx->imageBase, 1, nullptr);
                ++cursor;
            }
        }

        const auto entry = (BOOL(*)(void*, unsigned long, void*))ctx->entryPoint;
        return entry(ctx->imageBase, 1, ctx->loaderParams);
    }

    __declspec(noinline) long RemoteLoadLibrary(LoadLibContext* ctx) {
        const auto load = (long(*)(void*, unsigned long*, void*, void*))ctx->ldrLoadDll;
        return load(nullptr, nullptr, ctx->unicodeString, ctx->outHandle);
    }

#pragma runtime_checks("", restore)
#pragma optimize("", on)

    bool SnapshotModules(uint32_t pid, std::vector<ModuleEntry>& out) {
        out.clear();

        const HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid);
        if (snap == INVALID_HANDLE_VALUE) return false;

        MODULEENTRY32W entry{};
        entry.dwSize = sizeof(entry);
        if (Module32FirstW(snap, &entry)) {
            do {
                out.push_back({ entry.szModule, (uintptr_t)entry.modBaseAddr });
            } while (Module32NextW(snap, &entry));
        }
        CloseHandle(snap);
        return !out.empty();
    }

    bool EqualsNoCase(const std::wstring& a, const std::wstring& b) {
        return a.size() == b.size() && _wcsicmp(a.c_str(), b.c_str()) == 0;
    }

    uintptr_t FindModule(const std::vector<ModuleEntry>& mods, const std::wstring& name) {
        for (const auto& m : mods)
            if (EqualsNoCase(m.name, name)) return m.base;
        return 0;
    }

    bool WriteBytes(HANDLE proc, void* dest, const void* src, size_t size) {
        return WriteProcessMemory(proc, dest, src, size, nullptr) != FALSE;
    }

    bool ReadBytes(HANDLE proc, void* dest, const void* src, size_t size) {
        return ReadProcessMemory(proc, src, dest, size, nullptr) != FALSE;
    }

    bool ReadRemote(HANDLE proc, uintptr_t addr, void* out, size_t size) {
        return ReadProcessMemory(proc, (LPCVOID)addr, out, size, nullptr) != FALSE;
    }

    bool ReadRemoteString(HANDLE proc, uintptr_t addr, char* out, size_t capacity) {
        if (capacity == 0) return false;
        for (size_t i = 0; i + 1 < capacity; ++i) {
            char c = 0;
            if (!ReadRemote(proc, addr + i, &c, 1)) return false;
            out[i] = c;
            if (c == 0) return true;
        }
        out[capacity - 1] = 0;
        return true;
    }

    size_t StubSize(void* fn, size_t wanted) {
        MEMORY_BASIC_INFORMATION info{};
        if (!VirtualQuery(fn, &info, sizeof(info))) return wanted;
        const uintptr_t start = (uintptr_t)fn;
        const uintptr_t end = (uintptr_t)info.BaseAddress + info.RegionSize;
        if (end <= start) return wanted;
        const size_t available = (size_t)(end - start);
        return available < wanted ? available : wanted;
    }

    void* CopyStub(HANDLE proc, void* fn, size_t wanted) {
        const size_t size = StubSize(fn, wanted);
        if (size < 16) return nullptr;

        void* remote = VirtualAllocEx(proc, nullptr, size,
            MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
        if (!remote) return nullptr;

        if (!WriteBytes(proc, remote, fn, size)) {
            VirtualFreeEx(proc, remote, 0, MEM_RELEASE);
            return nullptr;
        }
        FlushInstructionCache(proc, remote, size);
        return remote;
    }

    bool RunRemote(HANDLE proc, void* start, void* param, DWORD& exitCode, std::string& error) {
        const HANDLE thread = CreateRemoteThread(proc, nullptr, 0,
            (LPTHREAD_START_ROUTINE)start, param, 0, nullptr);
        if (!thread) {
            error = "Could not start the remote thread (" + std::to_string(GetLastError()) + ")";
            return false;
        }

        const DWORD waited = WaitForSingleObject(thread, 30000);
        if (waited != WAIT_OBJECT_0) {
            CloseHandle(thread);
            error = "The remote call did not finish in time";
            return false;
        }

        DWORD code = 0;
        GetExitCodeThread(thread, &code);
        CloseHandle(thread);
        exitCode = code;
        return true;
    }

    bool LoadModuleRemote(HANDLE proc, uint32_t pid, const std::wstring& name,
        void* ldrLoadDll, std::string& error) {
        if (!ldrLoadDll) {
            error = "LdrLoadDll unavailable";
            return false;
        }

        struct Block {
            USHORT length;
            USHORT maximumLength;
            PWSTR buffer;
            HANDLE module;
            LoadLibContext context;
            wchar_t text[260];
        };

        Block block{};
        const size_t chars = name.size();
        if (chars >= 260) {
            error = "Module name too long";
            return false;
        }
        memcpy(block.text, name.c_str(), (chars + 1) * sizeof(wchar_t));

        void* remoteBlock = VirtualAllocEx(proc, nullptr, sizeof(Block),
            MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        if (!remoteBlock) {
            error = "Cannot allocate module name in the target";
            return false;
        }

        void* remoteStub = CopyStub(proc, (void*)&RemoteLoadLibrary, 512);
        if (!remoteStub) {
            VirtualFreeEx(proc, remoteBlock, 0, MEM_RELEASE);
            error = "Cannot place the loader stub in the target";
            return false;
        }

        block.length = (USHORT)(chars * sizeof(wchar_t));
        block.maximumLength = (USHORT)((chars + 1) * sizeof(wchar_t));
        block.buffer = (PWSTR)((uintptr_t)remoteBlock + offsetof(Block, text));
        block.module = nullptr;
        block.context.ldrLoadDll = ldrLoadDll;
        block.context.unicodeString = (void*)((uintptr_t)remoteBlock + offsetof(Block, length));
        block.context.outHandle = (void*)((uintptr_t)remoteBlock + offsetof(Block, module));

        if (!WriteBytes(proc, remoteBlock, &block, sizeof(block))) {
            VirtualFreeEx(proc, remoteStub, 0, MEM_RELEASE);
            VirtualFreeEx(proc, remoteBlock, 0, MEM_RELEASE);
            error = "Cannot write the module name into the target";
            return false;
        }

        DWORD result = 0;
        std::string runError;
        if (!RunRemote(proc, remoteStub, (void*)((uintptr_t)remoteBlock + offsetof(Block, context)),
                result, runError)) {
            VirtualFreeEx(proc, remoteStub, 0, MEM_RELEASE);
            VirtualFreeEx(proc, remoteBlock, 0, MEM_RELEASE);
            error = runError;
            return false;
        }

        HANDLE loaded = nullptr;
        ReadBytes(proc, &loaded, (void*)((uintptr_t)remoteBlock + offsetof(Block, module)), sizeof(loaded));

        VirtualFreeEx(proc, remoteStub, 0, MEM_RELEASE);
        VirtualFreeEx(proc, remoteBlock, 0, MEM_RELEASE);

        if ((LONG)result < 0 || loaded == nullptr) {
            std::string narrow;
            narrow.reserve(name.size());
            for (wchar_t c : name) narrow.push_back((char)c);
            error = "The target could not load " + narrow;
            return false;
        }
        return true;
    }

    struct ExportMap {
        bool valid = false;
        uintptr_t base = 0;
        uint32_t ordinalBase = 0;
        uint32_t dirStart = 0;
        uint32_t dirEnd = 0;
        std::vector<uint32_t> functions;
        std::unordered_map<std::string, uint16_t> names;
    };

    bool BuildExportMap(HANDLE proc, uintptr_t base, ExportMap& out) {
        out = ExportMap{};

        IMAGE_DOS_HEADER dos{};
        if (!ReadRemote(proc, base, &dos, sizeof(dos))) return false;
        if (dos.e_magic != IMAGE_DOS_SIGNATURE || dos.e_lfanew <= 0) return false;

        IMAGE_NT_HEADERS64 nt{};
        if (!ReadRemote(proc, base + dos.e_lfanew, &nt, sizeof(nt))) return false;
        if (nt.Signature != IMAGE_NT_SIGNATURE) return false;

        const auto& dir = nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT];
        if (dir.VirtualAddress == 0 || dir.Size < sizeof(IMAGE_EXPORT_DIRECTORY)) return false;

        IMAGE_EXPORT_DIRECTORY exp{};
        if (!ReadRemote(proc, base + dir.VirtualAddress, &exp, sizeof(exp))) return false;
        if (exp.NumberOfFunctions == 0) return false;

        out.functions.resize(exp.NumberOfFunctions);
        if (!ReadRemote(proc, base + exp.AddressOfFunctions, out.functions.data(),
                out.functions.size() * sizeof(uint32_t))) {
            return false;
        }

        std::vector<uint32_t> nameRvas(exp.NumberOfNames);
        std::vector<uint16_t> nameOrdinals(exp.NumberOfNames);
        if (exp.NumberOfNames != 0) {
            if (!ReadRemote(proc, base + exp.AddressOfNames, nameRvas.data(),
                    nameRvas.size() * sizeof(uint32_t))) {
                return false;
            }
            if (!ReadRemote(proc, base + exp.AddressOfNameOrdinals, nameOrdinals.data(),
                    nameOrdinals.size() * sizeof(uint16_t))) {
                return false;
            }
        }

        std::vector<uint8_t> block;
        if (dir.Size != 0) {
            block.resize(dir.Size);
            if (!ReadRemote(proc, base + dir.VirtualAddress, block.data(), block.size())) {
                block.clear();
            }
        }

        for (uint32_t i = 0; i < exp.NumberOfNames; ++i) {
            const uint32_t nameRva = nameRvas[i];
            std::string name;

            if (!block.empty() && nameRva >= dir.VirtualAddress &&
                (size_t)(nameRva - dir.VirtualAddress) < block.size()) {
                const char* text = (const char*)block.data() + (nameRva - dir.VirtualAddress);
                const size_t available = block.size() - (nameRva - dir.VirtualAddress);
                size_t length = 0;
                while (length < available && text[length] != 0) ++length;
                if (length < available) name.assign(text, length);
            }

            if (name.empty()) {
                char text[256] = { 0 };
                if (!ReadRemoteString(proc, base + nameRva, text, sizeof(text))) continue;
                name.assign(text);
            }

            if (!name.empty()) {
                out.names.emplace(std::move(name), nameOrdinals[i]);
            }
        }

        out.valid = true;
        out.base = base;
        out.ordinalBase = exp.Base;
        out.dirStart = dir.VirtualAddress;
        out.dirEnd = dir.VirtualAddress + dir.Size;
        return true;
    }

    const ExportMap& GetExportMap(HANDLE proc, std::unordered_map<uintptr_t, ExportMap>& cache,
        uintptr_t base) {
        const auto cached = cache.find(base);
        if (cached != cache.end()) return cached->second;

        ExportMap em;
        BuildExportMap(proc, base, em);
        return cache.emplace(base, std::move(em)).first->second;
    }

    bool ResolveModuleBase(HANDLE proc, uint32_t pid, std::vector<ModuleEntry>& modules,
        void* ldrLoadDll, const std::string& name, uintptr_t& base, std::string& error) {
        HMODULE local = LoadLibraryA(name.c_str());
        if (!local) {
            error = "This loader is missing " + name;
            return false;
        }

        char modulePath[MAX_PATH] = { 0 };
        GetModuleFileNameA(local, modulePath, MAX_PATH);
        const char* fileName = modulePath;
        for (const char* p = modulePath; *p; ++p) {
            if (*p == '\\' || *p == '/') fileName = p + 1;
        }

        std::string hostName = fileName[0] ? fileName : name;
        std::wstring wide(hostName.begin(), hostName.end());

        if (FindModule(modules, wide) == 0) {
            std::string loadError;
            if (!LoadModuleRemote(proc, pid, wide, ldrLoadDll, loadError)) {
                error = loadError;
                return false;
            }
            if (!SnapshotModules(pid, modules)) {
                error = "Cannot re-enumerate the modules of the game process";
                return false;
            }
        }

        base = FindModule(modules, wide);
        if (base == 0) {
            error = "The game does not have " + hostName;
            return false;
        }
        return true;
    }

    uintptr_t ResolveTargetExport(HANDLE proc, uint32_t pid, std::vector<ModuleEntry>& modules,
        void* ldrLoadDll, std::unordered_map<uintptr_t, ExportMap>& cache,
        uintptr_t base, uint32_t index, int depth) {
        if (depth > 8) return 0;

        const ExportMap& em = GetExportMap(proc, cache, base);
        if (!em.valid || index >= em.functions.size()) return 0;

        const uint32_t rva = em.functions[index];
        if (rva == 0) return 0;
        if (rva < em.dirStart || rva >= em.dirEnd) return base + rva;

        char forwarder[256] = { 0 };
        if (!ReadRemoteString(proc, base + rva, forwarder, sizeof(forwarder))) return 0;

        const std::string text(forwarder);
        const size_t dot = text.find('.');
        if (dot == std::string::npos || dot == 0 || dot + 1 >= text.size()) return 0;

        const std::string moduleName = text.substr(0, dot);
        const std::string functionName = text.substr(dot + 1);

        uintptr_t moduleBase = 0;
        std::string moduleError;
        if (!ResolveModuleBase(proc, pid, modules, ldrLoadDll, moduleName, moduleBase, moduleError)) {
            return 0;
        }

        const ExportMap& forwarded = GetExportMap(proc, cache, moduleBase);
        if (!forwarded.valid) return 0;

        if (functionName[0] == '#') {
            const uint32_t ordinal = (uint32_t)strtoul(functionName.c_str() + 1, nullptr, 10);
            if (ordinal < forwarded.ordinalBase) return 0;
            return ResolveTargetExport(proc, pid, modules, ldrLoadDll, cache, moduleBase,
                ordinal - forwarded.ordinalBase, depth + 1);
        }

        const auto named = forwarded.names.find(functionName);
        if (named == forwarded.names.end()) return 0;
        return ResolveTargetExport(proc, pid, modules, ldrLoadDll, cache, moduleBase,
            named->second, depth + 1);
    }

    uintptr_t ResolveTargetExportByName(HANDLE proc, uint32_t pid,
        std::vector<ModuleEntry>& modules, void* ldrLoadDll,
        std::unordered_map<uintptr_t, ExportMap>& cache, uintptr_t base, const char* name) {
        const ExportMap& em = GetExportMap(proc, cache, base);
        if (!em.valid) return 0;
        const auto it = em.names.find(name);
        if (it == em.names.end()) return 0;
        return ResolveTargetExport(proc, pid, modules, ldrLoadDll, cache, base, it->second, 0);
    }

    }

Result MapIntoProcess(uint32_t pid, const std::vector<uint8_t>& image,
    const void* params, size_t paramsSize) {
    Result r;

    if (image.size() < sizeof(IMAGE_DOS_HEADER)) {
        r.error = "Embedded module is too small";
        return r;
    }

    const auto* dos = (const IMAGE_DOS_HEADER*)image.data();
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) {
        r.error = "Embedded module has no DOS header";
        return r;
    }
    if (dos->e_lfanew <= 0 ||
        (size_t)dos->e_lfanew + sizeof(IMAGE_NT_HEADERS64) > image.size()) {
        r.error = "Embedded module has a broken header";
        return r;
    }

    const auto* nt = (const IMAGE_NT_HEADERS64*)(image.data() + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) {
        r.error = "Embedded module has no PE header";
        return r;
    }
    if (nt->FileHeader.Machine != IMAGE_FILE_MACHINE_AMD64 ||
        nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC) {
        r.error = "Embedded module is not 64-bit";
        return r;
    }
    if (!(nt->FileHeader.Characteristics & IMAGE_FILE_DLL)) {
        r.error = "Embedded payload is not a DLL";
        return r;
    }

    const auto& opt = nt->OptionalHeader;
    const uintptr_t preferred = (uintptr_t)opt.ImageBase;
    const size_t imageSize = opt.SizeOfImage;
    const size_t headersSize = opt.SizeOfHeaders;

    if (imageSize == 0 || headersSize == 0 || headersSize > imageSize) {
        r.error = "Embedded module has invalid sizes";
        return r;
    }

    std::vector<uint8_t> mapped(imageSize, 0);
    memcpy(mapped.data(), image.data(), headersSize);

    auto* outNt = (IMAGE_NT_HEADERS64*)(mapped.data() + dos->e_lfanew);
    auto* sections = IMAGE_FIRST_SECTION(outNt);

    for (WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i) {
        const auto& sec = sections[i];
        if (sec.SizeOfRawData == 0 || sec.PointerToRawData == 0) continue;
        if ((size_t)sec.PointerToRawData + sec.SizeOfRawData > image.size()) {
            r.error = "Embedded module has an out-of-range section";
            return r;
        }
        if ((size_t)sec.VirtualAddress + sec.SizeOfRawData > imageSize) {
            r.error = "Embedded module has an oversized section";
            return r;
        }
        memcpy(mapped.data() + sec.VirtualAddress,
            image.data() + sec.PointerToRawData, sec.SizeOfRawData);
    }

    HANDLE proc = OpenProcess(
        PROCESS_CREATE_THREAD | PROCESS_QUERY_INFORMATION | PROCESS_VM_OPERATION |
        PROCESS_VM_WRITE | PROCESS_VM_READ,
        FALSE, pid);
    if (!proc) {
        r.error = "Cannot open the game process (" + std::to_string(GetLastError()) + ")";
        return r;
    }

#ifdef _WIN64
    {
        BOOL wow64 = FALSE;
        if (IsWow64Process(proc, &wow64) && wow64) {
            CloseHandle(proc);
            r.error = "The game process is 32-bit";
            return r;
        }
    }
#endif

    void* remoteBase = VirtualAllocEx(proc, nullptr, imageSize,
        MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!remoteBase) {
        const DWORD err = GetLastError();
        CloseHandle(proc);
        r.error = "Cannot reserve memory in the game (" + std::to_string(err) + ")";
        return r;
    }

    void* tlsBlockRemote = nullptr;
    void* stubRemote = nullptr;
    void* paramsRemote = nullptr;

    auto fail = [&](const std::string& message) -> Result {
        if (stubRemote) VirtualFreeEx(proc, stubRemote, 0, MEM_RELEASE);
        if (paramsRemote) VirtualFreeEx(proc, paramsRemote, 0, MEM_RELEASE);
        if (tlsBlockRemote) VirtualFreeEx(proc, tlsBlockRemote, 0, MEM_RELEASE);
        VirtualFreeEx(proc, remoteBase, 0, MEM_RELEASE);
        CloseHandle(proc);
        Result e;
        e.error = message;
        return e;
    };

    const uintptr_t delta = (uintptr_t)remoteBase - preferred;
    if (delta != 0) {
        const auto& reloc = opt.DataDirectory[IMAGE_DIRECTORY_ENTRY_BASERELOC];
        if (reloc.Size == 0 || reloc.VirtualAddress == 0) {
            return fail("The game refused the preferred image base and there are no relocations");
        }

        auto* block = (IMAGE_BASE_RELOCATION*)(mapped.data() + reloc.VirtualAddress);
        const auto* blockEnd = mapped.data() + reloc.VirtualAddress + reloc.Size;
        if (blockEnd > mapped.data() + imageSize) {
            return fail("The module has a broken relocation table");
        }

        while ((uint8_t*)block < blockEnd && block->SizeOfBlock >= sizeof(IMAGE_BASE_RELOCATION)) {
            const size_t count = (block->SizeOfBlock - sizeof(IMAGE_BASE_RELOCATION)) / sizeof(WORD);
            auto* entries = (WORD*)(block + 1);

            for (size_t i = 0; i < count; ++i) {
                const WORD type = (WORD)(entries[i] >> 12);
                const WORD offset = (WORD)(entries[i] & 0x0FFF);
                const size_t target = (size_t)block->VirtualAddress + offset;
                if (target + sizeof(uint64_t) > imageSize) {
                    return fail("The module has an out-of-range relocation");
                }

                if (type == IMAGE_REL_BASED_DIR64) {
                    auto* slot = (uint64_t*)(mapped.data() + target);
                    *slot += (uint64_t)delta;
                }
                else if (type == IMAGE_REL_BASED_HIGHLOW) {
                    auto* slot = (uint32_t*)(mapped.data() + target);
                    *slot += (uint32_t)delta;
                }
            }

            block = (IMAGE_BASE_RELOCATION*)((uint8_t*)block + block->SizeOfBlock);
        }
    }

    const auto& importDir = opt.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (importDir.Size == 0 || importDir.VirtualAddress == 0) {
        return fail("The module has no import table");
    }

    std::vector<std::string> importNames;
    {
        auto* desc = (IMAGE_IMPORT_DESCRIPTOR*)(mapped.data() + importDir.VirtualAddress);
        for (; desc->Name != 0; ++desc) {
            const size_t nameOffset = desc->Name;
            if (nameOffset >= imageSize) return fail("The module has a broken import table");
            importNames.push_back((const char*)mapped.data() + nameOffset);
        }
    }
    if (importNames.empty()) return fail("The module has no imports");

    std::vector<ModuleEntry> targetModules;
    if (!SnapshotModules(pid, targetModules)) {
        return fail("Cannot enumerate the modules of the game process");
    }

    std::unordered_map<uintptr_t, ExportMap> exportCache;

    const uintptr_t ntdllBase = FindModule(targetModules, L"ntdll.dll");
    const uintptr_t kernel32Base = FindModule(targetModules, L"kernel32.dll");
    if (ntdllBase == 0 || kernel32Base == 0) {
        return fail("The game is missing core system modules");
    }

    void* ldrLoadDll = (void*)ResolveTargetExportByName(proc, pid, targetModules, nullptr,
        exportCache, ntdllBase, "LdrLoadDll");
    if (!ldrLoadDll) {
        return fail("Cannot resolve the module loader in the game");
    }

    std::vector<uintptr_t> remoteBases;
    remoteBases.reserve(importNames.size());

    for (const auto& name : importNames) {
        uintptr_t remoteModuleBase = 0;
        std::string moduleError;
        if (!ResolveModuleBase(proc, pid, targetModules, ldrLoadDll, name, remoteModuleBase, moduleError)) {
            return fail(moduleError);
        }
        remoteBases.push_back(remoteModuleBase);
    }

    {
        auto* desc = (IMAGE_IMPORT_DESCRIPTOR*)(mapped.data() + importDir.VirtualAddress);
        size_t moduleIndex = 0;

        for (; desc->Name != 0 && moduleIndex < remoteBases.size(); ++desc, ++moduleIndex) {
            const uintptr_t moduleBase = remoteBases[moduleIndex];
            const uint32_t lookupRva = desc->OriginalFirstThunk ? desc->OriginalFirstThunk : desc->FirstThunk;

            auto* lookup = (IMAGE_THUNK_DATA64*)(mapped.data() + lookupRva);
            auto* iat = (IMAGE_THUNK_DATA64*)(mapped.data() + desc->FirstThunk);

            for (; lookup->u1.AddressOfData != 0; ++lookup, ++iat) {
                uintptr_t address = 0;

                if (IMAGE_SNAP_BY_ORDINAL64(lookup->u1.Ordinal)) {
                    const ExportMap& map = GetExportMap(proc, exportCache, moduleBase);
                    if (!map.valid) {
                        return fail("The game does not expose the exports of " + importNames[moduleIndex]);
                    }
                    const uint32_t ordinal = (uint32_t)IMAGE_ORDINAL64(lookup->u1.Ordinal);
                    if (ordinal < map.ordinalBase) {
                        return fail("Cannot resolve an import for " + importNames[moduleIndex]);
                    }
                    address = ResolveTargetExport(proc, pid, targetModules, ldrLoadDll, exportCache,
                        moduleBase, ordinal - map.ordinalBase, 0);
                }
                else {
                    const size_t nameOffset = (size_t)lookup->u1.AddressOfData;
                    if (nameOffset + sizeof(IMAGE_IMPORT_BY_NAME) > imageSize) {
                        return fail("The module has a broken import name");
                    }
                    const auto* byName = (const IMAGE_IMPORT_BY_NAME*)(mapped.data() + nameOffset);
                    address = ResolveTargetExportByName(proc, pid, targetModules, ldrLoadDll,
                        exportCache, moduleBase, (const char*)byName->Name);
                }

                if (address == 0) {
                    return fail("Cannot resolve an import for " + importNames[moduleIndex]);
                }
                iat->u1.Function = (ULONGLONG)address;
            }
        }
    }

    uintptr_t addressOfIndex = 0;
    void* callbacksRemote = nullptr;

    {
        const auto& tlsDir = opt.DataDirectory[IMAGE_DIRECTORY_ENTRY_TLS];
        if (tlsDir.Size != 0 && tlsDir.VirtualAddress != 0) {
            auto* tls = (IMAGE_TLS_DIRECTORY64*)(mapped.data() + tlsDir.VirtualAddress);
            const size_t tlsSize = (size_t)tls->EndAddressOfRawData - (size_t)tls->StartAddressOfRawData;
            const size_t blockSize = tlsSize + tls->SizeOfZeroFill;

            if (blockSize != 0) {
                tlsBlockRemote = VirtualAllocEx(proc, nullptr, blockSize,
                    MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
                if (!tlsBlockRemote) {
                    return fail("Cannot allocate thread-local storage in the game");
                }

                if (tlsSize != 0) {
                    const uintptr_t sourceOffset = (uintptr_t)tls->StartAddressOfRawData - (uintptr_t)remoteBase;
                    if (sourceOffset + tlsSize > imageSize) {
                        return fail("The module has a broken TLS template");
                    }
                    std::vector<uint8_t> tlsData(tlsSize);
                    memcpy(tlsData.data(), mapped.data() + sourceOffset, tlsSize);
                    if (!WriteBytes(proc, tlsBlockRemote, tlsData.data(), tlsData.size())) {
                        return fail("Cannot write thread-local storage into the game");
                    }
                }
            }

            addressOfIndex = (uintptr_t)tls->AddressOfIndex;
            callbacksRemote = (void*)(uintptr_t)tls->AddressOfCallBacks;
            if (callbacksRemote &&
                ((uintptr_t)callbacksRemote - (uintptr_t)remoteBase) >= imageSize) {
                callbacksRemote = nullptr;
            }
        }
    }

    if (!WriteBytes(proc, remoteBase, mapped.data(), imageSize)) {
        return fail("Cannot write the module into the game");
    }

    for (WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i) {
        const auto& sec = sections[i];
        if (sec.SizeOfRawData == 0) continue;

        const DWORD characteristics = sec.Characteristics;
        DWORD protection = PAGE_READONLY;

        const bool executable = (characteristics & IMAGE_SCN_MEM_EXECUTE) != 0;
        const bool writable = (characteristics & IMAGE_SCN_MEM_WRITE) != 0;

        if (executable) protection = writable ? PAGE_EXECUTE_READWRITE : PAGE_EXECUTE_READ;
        else if (writable) protection = PAGE_READWRITE;

        DWORD old = 0;
        VirtualProtectEx(proc, (uint8_t*)remoteBase + sec.VirtualAddress,
            sec.SizeOfRawData, protection, &old);
    }

    {
        DWORD old = 0;
        VirtualProtectEx(proc, remoteBase, headersSize, PAGE_READONLY, &old);
    }

    FlushInstructionCache(proc, remoteBase, imageSize);

    stubRemote = CopyStub(proc, (void*)&RemoteEntry, 1024);
    if (!stubRemote) {
        return fail("Cannot place the bootstrap in the game");
    }

    RemoteContext context{};
    context.rtlAddFunctionTable = (void*)ResolveTargetExportByName(proc, pid, targetModules,
        ldrLoadDll, exportCache, ntdllBase, "RtlAddFunctionTable");
    context.imageBase = remoteBase;
    context.entryPoint = (uint8_t*)remoteBase + opt.AddressOfEntryPoint;
    context.tlsAlloc = (void*)ResolveTargetExportByName(proc, pid, targetModules, ldrLoadDll,
        exportCache, kernel32Base, "TlsAlloc");
    context.tlsSetValue = (void*)ResolveTargetExportByName(proc, pid, targetModules, ldrLoadDll,
        exportCache, kernel32Base, "TlsSetValue");
    context.addressOfIndex = (void*)addressOfIndex;
    context.tlsBlock = tlsBlockRemote;
    context.callbacks = callbacksRemote;

    if (!context.rtlAddFunctionTable || !context.tlsAlloc || !context.tlsSetValue) {
        return fail("Cannot resolve startup functions in the game");
    }

    {
        const auto& exceptionDir = opt.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXCEPTION];
        if (exceptionDir.Size != 0 && exceptionDir.VirtualAddress != 0) {
            context.pdata = (uint8_t*)remoteBase + exceptionDir.VirtualAddress;
            context.pdataCount = exceptionDir.Size / sizeof(RUNTIME_FUNCTION);
        }
    }

    if (params != nullptr && paramsSize != 0) {
        paramsRemote = VirtualAllocEx(proc, nullptr, paramsSize,
            MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        if (!paramsRemote) {
            return fail("Cannot allocate the loader parameters in the game");
        }
        if (!WriteBytes(proc, paramsRemote, params, paramsSize)) {
            return fail("Cannot write the loader parameters into the game");
        }
        context.loaderParams = paramsRemote;
    }

    void* contextRemote = VirtualAllocEx(proc, nullptr, sizeof(RemoteContext),
        MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!contextRemote) {
        return fail("Cannot allocate the bootstrap context in the game");
    }

    if (!WriteBytes(proc, contextRemote, &context, sizeof(context))) {
        VirtualFreeEx(proc, contextRemote, 0, MEM_RELEASE);
        return fail("Cannot write the bootstrap context into the game");
    }

    DWORD entryResult = 0;
    std::string runError;
    const bool ran = RunRemote(proc, stubRemote, contextRemote, entryResult, runError);

    VirtualFreeEx(proc, contextRemote, 0, MEM_RELEASE);

    if (!ran) {
        return fail(runError);
    }

    if (entryResult == 0) {
        return fail("The module refused to initialize in the game");
    }

    {
        std::vector<uint8_t> blank(headersSize, 0);
        DWORD old = 0;
        if (VirtualProtectEx(proc, remoteBase, headersSize, PAGE_READWRITE, &old)) {
            WriteBytes(proc, remoteBase, blank.data(), blank.size());
            VirtualProtectEx(proc, remoteBase, headersSize, PAGE_READONLY, &old);
        }
    }

    VirtualFreeEx(proc, stubRemote, 0, MEM_RELEASE);
    stubRemote = nullptr;

    r.ok = true;
    r.base = (uintptr_t)remoteBase;

    CloseHandle(proc);
    return r;
}

}