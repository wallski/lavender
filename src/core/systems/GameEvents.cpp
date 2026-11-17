#include "pch.h"
#include "GameEvents.h"
#include "../diagnostics/Log.h"
#include "../memory/PatternScan.h"
#include <vector>
#include <cstring>

namespace GameEvents {

    namespace {

        struct EventKey {
            uintptr_t hash;
            const char* name;
        };

        struct Listener {
            void** vtable;
            int debugId;
        };

        struct Entry {
            Listener listener;
            void* vtableData[3];
            Handler handler;
            char name[64];
            bool registered;
        };

        using GetControllerFn = uintptr_t(__fastcall*)(uintptr_t event, EventKey* key);
        using GetPawnFn = uintptr_t(__fastcall*)(uintptr_t event, EventKey* key);
        using GetIntFn = int(__fastcall*)(uintptr_t event, const char* key, int defaultValue);
        using RegisterFn = bool(__fastcall*)(uintptr_t manager, Listener* listener, const char* name, bool serverOnly);
        using UnregisterFn = void(__fastcall*)(uintptr_t manager, Listener* listener);

        static uintptr_t g_managerGlobal = 0;
        static uintptr_t g_getController = 0;
        static uintptr_t g_getPawn = 0;
        static uintptr_t g_getInt = 0;

        static std::vector<Entry*> g_entries;

        static bool ValidPtr(uintptr_t p) {
            return p >= 0x10000 && p < 0x00007FFFFFFFFFFFULL;
        }

        static uintptr_t ReadPtrAt(uintptr_t address) {
            __try {
                return *reinterpret_cast<uintptr_t*>(address);
            }
            __except (EXCEPTION_EXECUTE_HANDLER) {
                return 0;
            }
        }

        static uintptr_t Manager() {
            if (!g_managerGlobal) return 0;
            return ReadPtrAt(g_managerGlobal);
        }

        static uintptr_t VFunc(uintptr_t instance, int index) {
            if (!ValidPtr(instance)) return 0;

            const uintptr_t vtable = ReadPtrAt(instance);
            if (!ValidPtr(vtable)) return 0;

            const uintptr_t fn = ReadPtrAt(vtable + index * sizeof(uintptr_t));
            return ValidPtr(fn) ? fn : 0;
        }

        static void* __fastcall FireEvent(void* self, void* event) {
            const Listener* listener = reinterpret_cast<const Listener*>(self);
            if (listener) {
                for (Entry* entry : g_entries) {
                    if (entry && entry->registered && entry->listener.debugId == listener->debugId) {
                        if (entry->handler) entry->handler(event);
                        break;
                    }
                }
            }
            return nullptr;
        }

        static int __fastcall GetDebugId(void* self) {
            const Listener* listener = reinterpret_cast<const Listener*>(self);
            return listener ? listener->debugId : 0;
        }
    }

    bool Initialize() {
        const uintptr_t managerInstr = Memory::FindPattern("client.dll",
            "48 8B 0D ? ? ? ? 48 8B 01 FF 50 ? FF C3");
        if (managerInstr) {
            g_managerGlobal = Memory::ResolveRelativeAddress(managerInstr, 3, 7);
        }

        const uintptr_t tableInstr = Memory::FindPattern("client.dll",
            "48 8D 05 ? ? ? ? 4D 8B F8 48 89 01");
        if (tableInstr) {
            const uintptr_t table = Memory::ResolveRelativeAddress(tableInstr, 3, 7);
            if (ValidPtr(table)) {
                g_getController = ReadPtrAt(table + 0x80);
                g_getPawn = ReadPtrAt(table + 0x88);
            }
        }

        const uintptr_t intInstr = Memory::FindPattern("client.dll",
            "E8 ? ? ? ? 3D 00 80 00 00");
        if (intInstr) {
            g_getInt = Memory::ResolveRelativeAddress(intInstr, 1, 5);
        }

        Log("[Lavender] Events: manager %s, controller %s, pawn %s, getint %s\n",
            Manager() ? "ok" : "FAILED",
            ValidPtr(g_getController) ? "ok" : "FAILED",
            ValidPtr(g_getPawn) ? "ok" : "FAILED",
            ValidPtr(g_getInt) ? "ok" : "FAILED");

        return Manager() != 0 && g_getController != 0 && g_getPawn != 0;
    }

    void Shutdown() {
        const uintptr_t manager = Manager();
        const uintptr_t unregister = VFunc(manager, 5);

        for (Entry* entry : g_entries) {
            if (!entry) continue;
            if (entry->registered && unregister) {
                reinterpret_cast<UnregisterFn>(unregister)(manager, &entry->listener);
                entry->registered = false;
            }
            delete entry;
        }

        g_entries.clear();
        g_managerGlobal = 0;
        g_getController = 0;
        g_getPawn = 0;
        g_getInt = 0;
    }

    bool IsReady() {
        return Manager() != 0 && g_getController != 0 && g_getPawn != 0;
    }

    bool Add(const char* name, Handler handler) {
        if (!name || !handler) return false;

        const uintptr_t manager = Manager();
        if (!manager) return false;

        const uintptr_t registerFn = VFunc(manager, 3);
        if (!registerFn) return false;

        Entry* entry = new Entry{};
        entry->handler = handler;
        entry->registered = false;
        entry->name[0] = '\0';

        size_t nameLen = strlen(name);
        if (nameLen >= sizeof(entry->name)) nameLen = sizeof(entry->name) - 1;
        memcpy(entry->name, name, nameLen);
        entry->name[nameLen] = '\0';

        entry->vtableData[0] = nullptr;
        entry->vtableData[1] = reinterpret_cast<void*>(&FireEvent);
        entry->vtableData[2] = reinterpret_cast<void*>(&GetDebugId);

        entry->listener.vtable = entry->vtableData;
        entry->listener.debugId = static_cast<int>(g_entries.size()) + 1;

        entry->registered = reinterpret_cast<RegisterFn>(registerFn)(
            manager, &entry->listener, entry->name, false);
        if (!entry->registered) {
            delete entry;
            return false;
        }

        g_entries.push_back(entry);
        return true;
    }

    uintptr_t GetController(uintptr_t event, const char* key) {
        if (!event || !g_getController) return 0;
        EventKey eventKey{ 0, key };
        return reinterpret_cast<GetControllerFn>(g_getController)(event, &eventKey);
    }

    uintptr_t GetPawn(uintptr_t event, const char* key) {
        if (!event || !g_getPawn) return 0;
        EventKey eventKey{ 0, key };
        return reinterpret_cast<GetPawnFn>(g_getPawn)(event, &eventKey);
    }

    int GetInt(uintptr_t event, const char* key, int defaultValue) {
        if (!event || !g_getInt || !key) return defaultValue;
        return reinterpret_cast<GetIntFn>(g_getInt)(event, key, defaultValue);
    }
}
