#include "pch.h"
#include "Chams.h"
#include "../../../../config/OffsetConfig.h"
#include "../../../memory/PatternScan.h"
#include "../../combat/CombatShared.h"
#include "../../../diagnostics/Log.h"
#include "../../../diagnostics/Perf.h"
#include "../../../math/hash.hpp"
#include <algorithm>
#include <cstring>

namespace Chams {

    struct LayerCfg {
        volatile LONG enabled = 0;
        volatile LONG material = (LONG)Materials::Id::Flat;
        volatile LONG occluded = 0;
        float color[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
    };

    struct TargetCfg {
        volatile LONG enabled = 0;
        LayerCfg layers[(int)Layer::Count];
    };

    static TargetCfg g_targets[(int)Target::Count];

    using GeneratePrimitivesFn = void(__fastcall*)(void*, void*, void*, void*);

    static GeneratePrimitivesFn g_original = nullptr;
    static volatile LONG g_hookActive = 0;

    static constexpr int kMaxSlots = 8;
    static uintptr_t g_slotAddress[kMaxSlots] = {};
    static uintptr_t g_slotOriginal[kMaxSlots] = {};
    static int g_slotCount = 0;

    static constexpr uintptr_t kPrimitiveSize = 0x70;
    static constexpr uintptr_t kPrimitiveMaterialOffset = 0x20;
    static constexpr uintptr_t kPrimitiveMaterialCopyOffset = 0x28;
    static constexpr uintptr_t kPrimitiveColorOffset = 0x50;

    static constexpr int kMaxOverlayMaterials = 8;
    static volatile LONG g_overlayMaterialCount = 0;
    static uintptr_t g_overlayMaterials[kMaxOverlayMaterials] = {};

    static constexpr uint32_t kMaxOverlayScratch = 4096;
    static uint8_t* g_overlayScratch = nullptr;
    static volatile LONG g_overlayScratchBusy = 0;

    struct PrimitiveBuffer {
        uintptr_t fixedData;
        int32_t fixedCapacity;
        int32_t fixedCount;
        int32_t overflowCount;
        uint32_t reserved;
        uintptr_t overflowData;
        int32_t overflowCapacity;
        uint32_t allocationFlags;
    };

    static int ClampTarget(Target target) {
        const int index = (int)target;
        if (index < 0 || index >= (int)Target::Count) return 0;
        return index;
    }

    static int ClampLayer(Layer layer) {
        const int index = (int)layer;
        if (index < 0 || index >= (int)Layer::Count) return 0;
        return index;
    }

    static bool ValidPtr(uintptr_t p) {
        return p >= 0x10000 && p < 0x00007FFFFFFFFFFFULL;
    }

    template <typename T>
    static T SafeRead(uintptr_t address) {
        T out{};
        __try { out = *reinterpret_cast<T*>(address); }
        __except (EXCEPTION_EXECUTE_HANDLER) { out = T{}; }
        return out;
    }

    template <typename T>
    static bool SafeWrite(uintptr_t address, T value) {
        __try { *reinterpret_cast<T*>(address) = value; return true; }
        __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    }

    static uint32_t PackColor(const float* color) {
        auto clamp = [](float v) -> int {
            if (v <= 0.0f) return 0;
            if (v >= 1.0f) return 255;
            return (int)(v * 255.0f + 0.5f);
        };
        return (uint32_t)clamp(color[0])
            | ((uint32_t)clamp(color[1]) << 8)
            | ((uint32_t)clamp(color[2]) << 16)
            | ((uint32_t)clamp(color[3]) << 24);
    }

    static int PrimitiveCount(const PrimitiveBuffer& buffer) {
        if (buffer.fixedCount < 0 || buffer.overflowCount < 0) return -1;
        if (buffer.fixedCapacity < 0 || buffer.overflowCapacity < 0) return -1;
        if (buffer.fixedCount > buffer.fixedCapacity) return -1;
        if (buffer.overflowCount > buffer.overflowCapacity) return -1;
        if (buffer.fixedCount && !buffer.fixedData) return -1;
        if (buffer.overflowCount && !buffer.overflowData) return -1;
        constexpr int kLimit = 1 << 20;
        if (buffer.fixedCount > kLimit - buffer.overflowCount) return -1;
        return buffer.fixedCount + buffer.overflowCount;
    }

    static uintptr_t PrimitiveAt(const PrimitiveBuffer& buffer, int index) {
        const int total = PrimitiveCount(buffer);
        if (index < 0 || total < 0 || index >= total) return 0;
        if (index < buffer.fixedCount) {
            return buffer.fixedData + (uintptr_t)index * kPrimitiveSize;
        }
        return buffer.overflowData + (uintptr_t)(index - buffer.fixedCount) * kPrimitiveSize;
    }

    static bool ReadPrimitiveBuffer(uintptr_t address, PrimitiveBuffer& out) {
        if (!ValidPtr(address)) return false;
        out = SafeRead<PrimitiveBuffer>(address);
        return PrimitiveCount(out) >= 0;
    }

    static void ReplacePrimitive(uintptr_t primitive, uintptr_t material, uint32_t color) {
        if (!primitive || !material) return;
        SafeWrite<uintptr_t>(primitive + kPrimitiveMaterialOffset, material);
        SafeWrite<uintptr_t>(primitive + kPrimitiveMaterialCopyOffset, material);
        SafeWrite<uint32_t>(primitive + kPrimitiveColorOffset, color);
    }

    static uintptr_t ResolveMaterial(const LayerCfg& layer) {
        int id = (int)layer.material;
        if (id <= 0 || id >= (int)Materials::Id::Count) return 0;
        if (layer.occluded != 0) id = (int)Materials::IgnoreZ((Materials::Id)id);
        return Materials::Get((Materials::Id)id);
    }

    static void ClearSceneObjectFlags(uintptr_t sceneObject) {
        uint8_t flags = SafeRead<uint8_t>(sceneObject + 0x78);
        if (flags) {
            SafeWrite<uint8_t>(sceneObject + 0x78, (uint8_t)(flags & ~(1u << 3)));
        }
    }

    static void AddOverlayMaterial(uintptr_t material) {
        if (!material) return;
        const int count = (int)InterlockedCompareExchange(&g_overlayMaterialCount, 0, 0);
        for (int i = 0; i < count; i++) {
            if (g_overlayMaterials[i] == material) return;
        }
        if (count >= kMaxOverlayMaterials) return;
        const LONG index = InterlockedIncrement(&g_overlayMaterialCount) - 1;
        if (index >= 0 && index < kMaxOverlayMaterials) {
            g_overlayMaterials[index] = material;
        }
        else {
            InterlockedDecrement(&g_overlayMaterialCount);
        }
    }

    static bool IsOverlayMaterial(uintptr_t material) {
        if (!material) return false;
        const int count = (int)InterlockedCompareExchange(&g_overlayMaterialCount, 0, 0);
        if (count > kMaxOverlayMaterials) return false;
        for (int i = 0; i < count; i++) {
            if (g_overlayMaterials[i] == material) return true;
        }
        return false;
    }

    static bool ApplyLayer(void* thisptr, void* sceneObject, void* sceneView,
        void* primitiveBuffer, const LayerCfg& layer, bool overlay)
    {
        const uintptr_t material = ResolveMaterial(layer);
        if (!material) return false;

        const uintptr_t bufferAddress = (uintptr_t)primitiveBuffer;
        PrimitiveBuffer before{};
        if (!ReadPrimitiveBuffer(bufferAddress, before)) return false;
        const int previous = PrimitiveCount(before);

        g_original(thisptr, sceneObject, sceneView, primitiveBuffer);

        PrimitiveBuffer after{};
        if (!ReadPrimitiveBuffer(bufferAddress, after)) return false;
        const int current = PrimitiveCount(after);
        if (previous < 0 || current <= previous) return false;

        const uint32_t color = PackColor(layer.color);
        for (int i = previous; i < current; i++) {
            const uintptr_t primitive = PrimitiveAt(after, i);
            ReplacePrimitive(primitive, material, color);
        }

        if (overlay) AddOverlayMaterial(material);
        return true;
    }

    static bool ApplyConfig(void* thisptr, void* sceneObject, void* sceneView,
        void* primitiveBuffer, const TargetCfg& cfg)
    {
        bool drew = false;

        const LayerCfg& secondary = cfg.layers[(int)Layer::Secondary];
        const LayerCfg& primary = cfg.layers[(int)Layer::Primary];
        const LayerCfg& overlay = cfg.layers[(int)Layer::Overlay];

        if (secondary.enabled) drew = ApplyLayer(thisptr, sceneObject, sceneView, primitiveBuffer, secondary, false) || drew;
        if (primary.enabled) drew = ApplyLayer(thisptr, sceneObject, sceneView, primitiveBuffer, primary, false) || drew;

        if (!drew && overlay.enabled) {
            g_original(thisptr, sceneObject, sceneView, primitiveBuffer);
            drew = true;
        }

        if (overlay.enabled) {
            ApplyLayer(thisptr, sceneObject, sceneView, primitiveBuffer, overlay, true);
        }

        return drew;
    }

    static bool HasAnyLayer(const TargetCfg& cfg) {
        return cfg.layers[(int)Layer::Primary].enabled != 0
            || cfg.layers[(int)Layer::Secondary].enabled != 0
            || cfg.layers[(int)Layer::Overlay].enabled != 0;
    }

    static void LogAppliedOnce(Target target) {
        static volatile LONG logged[(int)Target::Count] = {};
        const int index = ClampTarget(target);
        if (InterlockedExchange(&logged[index], 1) == 0) {
            Log("[Lavender] Chams: %s applied\n", TargetName(target));
        }
    }

    static bool ApplyItemChams(void* thisptr, void* sceneObject, void* sceneView,
        void* primitiveBuffer, uint32_t schemaHash)
    {
        const CombatShared::ItemGroup group = CombatShared::GetItemGroupFromSchema(schemaHash);
        if (group == CombatShared::ItemGroup::None) return false;

        const Target target = (Target)((int)Target::ItemPistol + (int)group);
        const TargetCfg& cfg = g_targets[(int)target];
        if (!cfg.enabled || !HasAnyLayer(cfg)) return false;

        ClearSceneObjectFlags((uintptr_t)sceneObject);
        const bool applied = ApplyConfig(thisptr, sceneObject, sceneView, primitiveBuffer, cfg);
        if (applied) LogAppliedOnce(target);
        return applied;
    }

    static bool ApplyPlayerChams(void* thisptr, void* sceneObject, void* sceneView, void* primitiveBuffer) {
        if (!sceneObject || !primitiveBuffer || !g_original) return false;

        const uintptr_t object = (uintptr_t)sceneObject;
        const uint32_t ownerHandle = SafeRead<uint32_t>(object + 0xc0);
        if (!ownerHandle || ownerHandle == 0xffffffff) return false;

        const uintptr_t owner = CombatShared::GetEntityByHandle(ownerHandle);
        if (!ValidPtr(owner)) return false;

        const char* schemaName = CombatShared::GetSchemaName(owner);
        if (!schemaName || !schemaName[0]) return false;

        const uint32_t schemaHash = fnv1a::runtime_hash(schemaName);

        if (schemaHash == "C_CS2HudModelArms"_hash || schemaHash == "C_CS2HudModelWeapon"_hash) {
            const TargetCfg& local = g_targets[(int)Target::Local];
            if (!local.enabled || !HasAnyLayer(local)) return false;

            ClearSceneObjectFlags(object);
            const bool applied = ApplyConfig(thisptr, sceneObject, sceneView, primitiveBuffer, local);
            if (applied) LogAppliedOnce(Target::Local);
            return applied;
        }

        if (schemaHash != "C_CSPlayerPawn"_hash) {
            return ApplyItemChams(thisptr, sceneObject, sceneView, primitiveBuffer, schemaHash);
        }

        const uintptr_t localPawn = CombatShared::GetLocalPawn();
        const int localTeam = ValidPtr(localPawn)
            ? SafeRead<int>(localPawn + OffsetConfig::fields.m_iTeamNum) : 0;
        const int team = SafeRead<int>(owner + OffsetConfig::fields.m_iTeamNum);
        const int health = SafeRead<int>(owner + OffsetConfig::fields.m_iHealth);

        const bool isLocal = owner == localPawn;
        const bool isEnemy = localTeam == 0 || team != localTeam;
        const bool isDead = health <= 0;

        Target target;
        if (isDead) {
            target = isLocal ? Target::LocalRagdoll
                : (isEnemy ? Target::EnemyRagdoll : Target::TeamRagdoll);
        }
        else {
            target = isLocal ? Target::Local
                : (isEnemy ? Target::Enemy : Target::Team);
        }

        const TargetCfg& cfg = g_targets[(int)target];
        if (!cfg.enabled || !HasAnyLayer(cfg)) return false;

        ClearSceneObjectFlags(object);
        const bool applied = ApplyConfig(thisptr, sceneObject, sceneView, primitiveBuffer, cfg);
        if (applied) LogAppliedOnce(target);
        return applied;
    }

    static void __fastcall GeneratePrimitivesDetour(void* thisptr, void* sceneObject,
        void* sceneView, void* primitiveBuffer)
    {
        if (!g_original) return;

        const long long start = Perf::Now();

        __try {
            if (ApplyPlayerChams(thisptr, sceneObject, sceneView, primitiveBuffer)) {
                Perf::Add(Perf::Slot::Chams, Perf::Now() - start);
                return;
            }
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
        }

        g_original(thisptr, sceneObject, sceneView, primitiveBuffer);
        Perf::Add(Perf::Slot::Chams, Perf::Now() - start);
    }

    static void InitDefaults() {
        for (int t = 0; t < (int)Target::Count; t++) {
            g_targets[t].enabled = 0;
            for (int l = 0; l < (int)Layer::Count; l++) {
                LayerCfg& layer = g_targets[t].layers[l];
                layer.enabled = 0;
                layer.material = (LONG)Materials::Id::Flat;
                layer.occluded = 0;
                layer.color[0] = 1.0f;
                layer.color[1] = 1.0f;
                layer.color[2] = 1.0f;
                layer.color[3] = 1.0f;
            }
        }

        TargetCfg& enemy = g_targets[(int)Target::Enemy];
        enemy.enabled = 0;

        LayerCfg& primary = enemy.layers[(int)Layer::Primary];
        primary.enabled = 0;
        primary.material = (LONG)Materials::Id::Flat;
        primary.occluded = 0;
        primary.color[0] = 0.68f;
        primary.color[1] = 0.75f;
        primary.color[2] = 1.00f;
        primary.color[3] = 0.60f;

        LayerCfg& secondary = enemy.layers[(int)Layer::Secondary];
        secondary.enabled = 0;
        secondary.material = (LONG)Materials::Id::Flat;
        secondary.occluded = 1;
        secondary.color[0] = 1.00f;
        secondary.color[1] = 0.82f;
        secondary.color[2] = 0.95f;
        secondary.color[3] = 0.46f;
    }

    static int PatchReferences(uintptr_t function, uintptr_t detour) {
        const HMODULE module = GetModuleHandleA("scenesystem.dll");
        if (!module) return 0;

        MODULEINFO info{};
        if (!GetModuleInformation(GetCurrentProcess(), module, &info, sizeof(info))) return 0;

        const uintptr_t base = (uintptr_t)info.lpBaseOfDll;
        const uintptr_t end = base + info.SizeOfImage;

        uintptr_t address = base;
        int found = 0;

        while (address < end && found < kMaxSlots) {
            MEMORY_BASIC_INFORMATION mbi{};
            if (!VirtualQuery((void*)address, &mbi, sizeof(mbi))) break;

            const uintptr_t regionStart = (uintptr_t)mbi.BaseAddress;
            const uintptr_t regionEnd = regionStart + mbi.RegionSize;
            if (regionEnd <= address) break;

            const bool executable = (mbi.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ
                | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)) != 0;

            if (mbi.State == MEM_COMMIT && !executable) {
                for (uintptr_t p = regionStart; p + sizeof(uintptr_t) <= regionEnd && found < kMaxSlots; p += 8) {
                    uintptr_t value = 0;
                    __try { value = *reinterpret_cast<uintptr_t*>(p); }
                    __except (EXCEPTION_EXECUTE_HANDLER) { continue; }

                    if (value != function) continue;

                    DWORD oldProtect = 0;
                    if (!VirtualProtect((void*)p, sizeof(uintptr_t), PAGE_READWRITE, &oldProtect)) continue;

                    g_slotAddress[found] = p;
                    g_slotOriginal[found] = value;
                    *reinterpret_cast<uintptr_t*>(p) = detour;

                    VirtualProtect((void*)p, sizeof(uintptr_t), oldProtect, &oldProtect);
                    FlushInstructionCache(GetCurrentProcess(), (void*)p, sizeof(uintptr_t));
                    found++;
                }
            }

            address = regionEnd;
        }

        return found;
    }

    static void ResetHookState() {
        for (int i = 0; i < g_slotCount && i < kMaxSlots; i++) {
            if (!g_slotAddress[i]) continue;
            DWORD oldProtect = 0;
            if (VirtualProtect((void*)g_slotAddress[i], sizeof(uintptr_t), PAGE_READWRITE, &oldProtect)) {
                *reinterpret_cast<uintptr_t*>(g_slotAddress[i]) = g_slotOriginal[i];
                VirtualProtect((void*)g_slotAddress[i], sizeof(uintptr_t), oldProtect, &oldProtect);
                FlushInstructionCache(GetCurrentProcess(), (void*)g_slotAddress[i], sizeof(uintptr_t));
            }
            g_slotAddress[i] = 0;
            g_slotOriginal[i] = 0;
        }
        g_slotCount = 0;
        g_original = nullptr;
        InterlockedExchange(&g_hookActive, 0);
    }

    bool Initialize() {
        if (g_hookActive) return true;

        InitDefaults();

        static const char* kSignature =
            "48 8B C4 48 89 58 20 4C 89 40 18 48 89 50 10 48 89 48 08 "
            "55 56 57 41 54 41 55 41 56 41 57 48 8D A8 ? ? ? ? 48 81 EC";

        const uintptr_t function = Memory::FindPattern("scenesystem.dll", kSignature);
        if (!function) return false;

        const uintptr_t detour = (uintptr_t)&GeneratePrimitivesDetour;
        const int patched = PatchReferences(function, detour);
        if (patched <= 0) return false;

        g_original = reinterpret_cast<GeneratePrimitivesFn>(function);
        InterlockedExchange(&g_hookActive, 1);
        g_slotCount = patched;
        return true;
    }

    void Shutdown() {
        ResetHookState();
        InterlockedExchange(&g_overlayMaterialCount, 0);
        for (int i = 0; i < kMaxOverlayMaterials; i++) g_overlayMaterials[i] = 0;

        InterlockedExchange(&g_overlayScratchBusy, 0);
        if (g_overlayScratch) {
            VirtualFree(g_overlayScratch, 0, MEM_RELEASE);
            g_overlayScratch = nullptr;
        }
    }

    bool IsHookActive() {
        return g_hookActive != 0;
    }

    bool IsTargetEnabled(Target target) {
        return g_targets[ClampTarget(target)].enabled != 0;
    }

    void SetTargetEnabled(Target target, bool enabled) {
        InterlockedExchange(&g_targets[ClampTarget(target)].enabled, enabled ? 1 : 0);
    }

    bool IsLayerEnabled(Target target, Layer layer) {
        return g_targets[ClampTarget(target)].layers[ClampLayer(layer)].enabled != 0;
    }

    void SetLayerEnabled(Target target, Layer layer, bool enabled) {
        InterlockedExchange(&g_targets[ClampTarget(target)].layers[ClampLayer(layer)].enabled, enabled ? 1 : 0);
    }

    int GetLayerMaterial(Target target, Layer layer) {
        return (int)g_targets[ClampTarget(target)].layers[ClampLayer(layer)].material;
    }

    void SetLayerMaterial(Target target, Layer layer, int material) {
        if (material < 0) material = 0;
        if (material >= (int)Materials::Id::Count) material = (int)Materials::Id::Count - 1;
        InterlockedExchange(&g_targets[ClampTarget(target)].layers[ClampLayer(layer)].material, material);
    }

    bool IsLayerOccluded(Target target, Layer layer) {
        return g_targets[ClampTarget(target)].layers[ClampLayer(layer)].occluded != 0;
    }

    void SetLayerOccluded(Target target, Layer layer, bool occluded) {
        InterlockedExchange(&g_targets[ClampTarget(target)].layers[ClampLayer(layer)].occluded, occluded ? 1 : 0);
    }

    float* GetLayerColor(Target target, Layer layer) {
        return g_targets[ClampTarget(target)].layers[ClampLayer(layer)].color;
    }

    void SetLayerColor(Target target, Layer layer, const float color[4]) {
        float* dst = g_targets[ClampTarget(target)].layers[ClampLayer(layer)].color;
        dst[0] = color[0];
        dst[1] = color[1];
        dst[2] = color[2];
        dst[3] = color[3];
    }

    const char* TargetName(Target target) {
        switch (ClampTarget(target)) {
        case (int)Target::Enemy: return "Enemy";
        case (int)Target::Team: return "Team";
        case (int)Target::Local: return "Local";
        case (int)Target::EnemyRagdoll: return "Enemy ragdoll";
        case (int)Target::TeamRagdoll: return "Team ragdoll";
        case (int)Target::LocalRagdoll: return "Local ragdoll";
        case (int)Target::ItemPistol: return "Pistol";
        case (int)Target::ItemSmg: return "SMG";
        case (int)Target::ItemRifle: return "Rifle";
        case (int)Target::ItemShotgun: return "Shotgun";
        case (int)Target::ItemSniper: return "Sniper";
        case (int)Target::ItemOther: return "Other";
        default: return "Enemy";
        }
    }

    const char* LayerName(Layer layer) {
        switch (ClampLayer(layer)) {
        case (int)Layer::Primary: return "Primary";
        case (int)Layer::Secondary: return "Secondary";
        case (int)Layer::Overlay: return "Overlay";
        default: return "Primary";
        }
    }

    static constexpr int kMaxMaterialCache = 32;

    static void CollectChamsMaterials(uintptr_t* out, int& count) {
        count = 0;

        static const Target kPlayerTargets[] = {
            Target::Enemy, Target::Team, Target::Local,
            Target::EnemyRagdoll, Target::TeamRagdoll, Target::LocalRagdoll
        };

        for (const Target target : kPlayerTargets) {
            const TargetCfg& cfg = g_targets[(int)target];
            if (!cfg.enabled) continue;

            for (int l = 0; l < (int)Layer::Count; l++) {
                const LayerCfg& layer = cfg.layers[l];
                if (!layer.enabled) continue;

                const uintptr_t material = ResolveMaterial(layer);
                if (!material) continue;

                bool known = false;
                for (int i = 0; i < count; i++) {
                    if (out[i] == material) {
                        known = true;
                        break;
                    }
                }

                if (known) continue;
                if (count < kMaxMaterialCache) out[count++] = material;
            }
        }
    }

    static bool ContainsMaterial(const uintptr_t* list, int count, uintptr_t material) {
        for (int i = 0; i < count; i++) {
            if (list[i] == material) return true;
        }
        return false;
    }

    static void PatchUnpatchedPlayers(uintptr_t entries, uint32_t count) {
        uintptr_t materials[kMaxMaterialCache];
        int materialCount = 0;
        CollectChamsMaterials(materials, materialCount);
        if (materialCount == 0) return;

        const uintptr_t localPawn = CombatShared::GetLocalPawn();
        const int localTeam = ValidPtr(localPawn)
            ? SafeRead<int>(localPawn + OffsetConfig::fields.m_iTeamNum) : 0;

        for (uint32_t i = 0; i < count; i++) {
            const uintptr_t primitive = entries + (uintptr_t)i * kPrimitiveSize;
            const uintptr_t material = SafeRead<uintptr_t>(primitive + kPrimitiveMaterialOffset);
            if (!material || ContainsMaterial(materials, materialCount, material)) continue;

            const uintptr_t sceneObject = SafeRead<uintptr_t>(primitive + 0x18);
            if (!ValidPtr(sceneObject)) continue;

            const uint32_t handle = SafeRead<uint32_t>(sceneObject + 0xc0);
            if (!handle || handle == 0xffffffff) continue;

            const uintptr_t entity = CombatShared::GetEntityByHandle(handle);
            if (!ValidPtr(entity)) continue;

            const char* schemaName = CombatShared::GetSchemaName(entity);
            if (!schemaName || fnv1a::runtime_hash(schemaName) != "C_CSPlayerPawn"_hash) continue;

            const int team = SafeRead<int>(entity + OffsetConfig::fields.m_iTeamNum);
            const int health = SafeRead<int>(entity + OffsetConfig::fields.m_iHealth);
            const bool isLocal = entity == localPawn;
            const bool isEnemy = localTeam == 0 || team != localTeam;
            const bool isDead = health <= 0;

            Target target;
            if (isDead) {
                target = isLocal ? Target::LocalRagdoll
                    : (isEnemy ? Target::EnemyRagdoll : Target::TeamRagdoll);
            }
            else {
                target = isLocal ? Target::Local
                    : (isEnemy ? Target::Enemy : Target::Team);
            }

            const TargetCfg& cfg = g_targets[(int)target];
            if (!cfg.enabled) continue;

            const LayerCfg* layer = nullptr;
            if (cfg.layers[(int)Layer::Primary].enabled) {
                layer = &cfg.layers[(int)Layer::Primary];
            }
            else if (cfg.layers[(int)Layer::Secondary].enabled) {
                layer = &cfg.layers[(int)Layer::Secondary];
            }
            if (!layer) continue;

            const uintptr_t replacement = ResolveMaterial(*layer);
            if (!replacement) continue;

            ReplacePrimitive(primitive, replacement, PackColor(layer->color));
        }
    }

    static uint8_t* GetOverlayScratch() {
        uint8_t* scratch = g_overlayScratch;
        if (scratch) return scratch;

        scratch = (uint8_t*)VirtualAlloc(nullptr, (size_t)kMaxOverlayScratch * kPrimitiveSize,
            MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
        if (!scratch) return nullptr;

        g_overlayScratch = scratch;
        return scratch;
    }

    static void SortOverlayPrimitives(uintptr_t entries, uint32_t count) {
        if (count < 2 || InterlockedCompareExchange(&g_overlayMaterialCount, 0, 0) <= 0) return;

        uint32_t overlayCount = 0;
        for (uint32_t i = 0; i < count; ++i) {
            const uintptr_t material = SafeRead<uintptr_t>(entries + (uintptr_t)i * kPrimitiveSize
                + kPrimitiveMaterialOffset);
            if (IsOverlayMaterial(material)) overlayCount++;
        }

        if (overlayCount == 0 || overlayCount >= count) return;
        if (overlayCount > kMaxOverlayScratch) return;

        uint8_t* scratch = GetOverlayScratch();
        if (!scratch) return;

        if (InterlockedCompareExchange(&g_overlayScratchBusy, 1, 0) != 0) return;

        uint32_t write = 0;
        uint32_t stashed = 0;
        for (uint32_t i = 0; i < count; ++i) {
            const uintptr_t source = entries + (uintptr_t)i * kPrimitiveSize;
            const uintptr_t material = SafeRead<uintptr_t>(source + kPrimitiveMaterialOffset);

            if (IsOverlayMaterial(material)) {
                memcpy(scratch + (size_t)stashed * kPrimitiveSize, (const void*)source, kPrimitiveSize);
                stashed++;
                continue;
            }

            if (write != i) {
                memcpy((void*)(entries + (uintptr_t)write * kPrimitiveSize),
                    (const void*)source, kPrimitiveSize);
            }
            write++;
        }

        for (uint32_t i = 0; i < stashed; ++i) {
            memcpy((void*)(entries + (uintptr_t)(write + i) * kPrimitiveSize),
                scratch + (size_t)i * kPrimitiveSize, kPrimitiveSize);
        }

        InterlockedExchange(&g_overlayScratchBusy, 0);
    }

    void OnSortCall(void* array, uint32_t count) {
        const uintptr_t entries = (uintptr_t)array;
        if (!ValidPtr(entries) || count == 0 || count > 65536) return;

        const long long start = Perf::Now();

        __try {
            PatchUnpatchedPlayers(entries, count);

            if (IsHookActive()) {
                SortOverlayPrimitives(entries, count);
            }
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
            InterlockedExchange(&g_overlayScratchBusy, 0);
        }

        Perf::Add(Perf::Slot::Sort, Perf::Now() - start);
    }
}