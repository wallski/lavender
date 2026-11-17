#include "pch.h"
#include "OffsetManager.h"
#include "../diagnostics/Log.h"
#include "PatternScan.h"

namespace Offsets {

    static uintptr_t ResolveMovRip(const char* module, const char* pattern) {
        uintptr_t instr = Memory::FindPattern(module, pattern);
        if (!instr) {
            Log("[Offsets] FAIL: pattern not found in %s\n", module);
            return 0;
        }
        int32_t rel = *reinterpret_cast<int32_t*>(instr + 3);
        return instr + 7 + rel;
    }

    bool Initialize() {
        Log("[Offsets] Resolving engine globals...\n");

        dwEntityList = ResolveMovRip("client.dll", "48 89 0D ? ? ? ? E9 ? ? ? ? CC");
        Log("[Offsets]   dwEntityList            = 0x%llX\n", (unsigned long long)dwEntityList);

        dwViewMatrix = ResolveMovRip("client.dll", "48 8D 0D ? ? ? ? 48 C1 E0 06");
        Log("[Offsets]   dwViewMatrix            = 0x%llX\n", (unsigned long long)dwViewMatrix);

        dwLocalPlayerController = ResolveMovRip("client.dll", "48 8B 05 ? ? ? ? 41 89 BE");
        Log("[Offsets]   dwLocalPlayerController = 0x%llX\n", (unsigned long long)dwLocalPlayerController);

        dwLocalPlayerPawn = ResolveMovRip("client.dll", "48 8D 05 ? ? ? ? C3 CC CC CC CC CC CC CC CC 40 53 56 41 54");
        Log("[Offsets]   dwLocalPlayerPawn       = 0x%llX\n", (unsigned long long)dwLocalPlayerPawn);

        dwGlobalVars = ResolveMovRip("engine2.dll", "48 8B 0D ? ? ? ? 48 8B 01 FF 50");
        Log("[Offsets]   dwGlobalVars            = 0x%llX\n", (unsigned long long)dwGlobalVars);

        dwGameRules = ResolveMovRip("client.dll", "F6 C1 01 0F 85 ? ? ? ? 4C 8B 05 ? ? ? ? 4D 85");
        Log("[Offsets]   dwGameRules             = 0x%llX\n", (unsigned long long)dwGameRules);

        int resolved = 0;
        if (dwEntityList) resolved++;
        if (dwViewMatrix) resolved++;
        if (dwLocalPlayerController) resolved++;
        if (dwLocalPlayerPawn) resolved++;
        if (dwGlobalVars) resolved++;
        if (dwGameRules) resolved++;

        Log("[Offsets] %d/6 globals resolved.\n", resolved);
        return resolved > 0;
    }
}
