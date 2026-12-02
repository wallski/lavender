#include "pch.h"
#include "Crash.h"

namespace Crash {

    namespace {

        struct BeatEntry {
            volatile unsigned long long tick;
            volatile unsigned long tid;
            volatile unsigned long long a;
            volatile unsigned long long b;
            char tag[40];
        };

        constexpr LONG kBeatCount = 512;
        constexpr LONG kBeatMask = kBeatCount - 1;

        static BeatEntry g_beats[kBeatCount];
        static volatile LONG g_beatPos = 0;
        static volatile LONG g_writing = 0;

        static LPTOP_LEVEL_EXCEPTION_FILTER g_prevFilter = nullptr;
        static PVOID g_vehHandle = nullptr;
        static uintptr_t g_clientBase = 0;

        static void CopyTag(char* dst, const char* src) {
            int i = 0;
            if (src) {
                while (i < 39 && src[i]) {
                    dst[i] = src[i];
                    ++i;
                }
            }
            dst[i] = '\0';
        }

        static char* AppendStr(char* p, const char* s) {
            while (*s) *p++ = *s++;
            return p;
        }

        static char* AppendHex(char* p, unsigned long long v) {
            *p++ = '0';
            *p++ = 'x';
            char tmp[16];
            int n = 0;
            if (v == 0) tmp[n++] = '0';
            while (v) {
                tmp[n++] = "0123456789abcdef"[v & 0xF];
                v >>= 4;
            }
            while (n > 0) *p++ = tmp[--n];
            return p;
        }

        static char* AppendDec(char* p, unsigned long long v) {
            char tmp[24];
            int n = 0;
            if (v == 0) tmp[n++] = '0';
            while (v) {
                tmp[n++] = static_cast<char>('0' + (v % 10));
                v /= 10;
            }
            while (n > 0) *p++ = tmp[--n];
            return p;
        }

        static char* AppendReg(char* p, const char* name, unsigned long long v) {
            *p++ = ' ';
            p = AppendStr(p, name);
            *p++ = '=';
            return AppendHex(p, v);
        }

        static HANDLE OpenLogFile() {
            wchar_t dir[MAX_PATH] = {};
            const DWORD n = GetTempPathW(MAX_PATH, dir);
            if (n == 0 || n >= MAX_PATH) return INVALID_HANDLE_VALUE;

            wchar_t path[MAX_PATH] = {};
            wsprintfW(path, L"%slavender_crash.log", dir);
            return CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ,
                nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        }

        static void WriteAll(HANDLE file, const char* data, DWORD len) {
            DWORD written = 0;
            WriteFile(file, data, len, &written, nullptr);
        }

        static void WriteBeats(HANDLE file) {
            const LONG pos = g_beatPos;
            const LONG count = pos < kBeatCount ? pos : kBeatCount;
            for (LONG k = 0; k < count; ++k) {
                const LONG idx = (pos - 1 - k) & kBeatMask;
                const BeatEntry& e = g_beats[idx];
                char line[192];
                char* q = line;
                q = AppendStr(q, "  t=");
                q = AppendDec(q, e.tick);
                q = AppendStr(q, " tid=");
                q = AppendDec(q, e.tid);
                q = AppendStr(q, " ");
                char tag[41];
                for (int i = 0; i < 40; ++i) tag[i] = e.tag[i];
                tag[40] = '\0';
                q = AppendStr(q, tag);
                if (e.a || e.b) {
                    q = AppendStr(q, " a=");
                    q = AppendHex(q, e.a);
                    q = AppendStr(q, " b=");
                    q = AppendHex(q, e.b);
                }
                q = AppendStr(q, "\n");
                WriteAll(file, line, static_cast<DWORD>(q - line));
            }
        }

        static void WriteReport(EXCEPTION_POINTERS* info, const char* kind) {
            if (InterlockedExchange(&g_writing, 1) != 0) return;
            HANDLE file = OpenLogFile();
            if (file == INVALID_HANDLE_VALUE) return;

            char buf[1024];
            char* p = buf;
            if (info && info->ExceptionRecord) {
                const EXCEPTION_RECORD* er = info->ExceptionRecord;
                p = AppendStr(p, kind);
                p = AppendStr(p, " code=");
                p = AppendHex(p, er->ExceptionCode);
                p = AppendStr(p, " addr=");
                p = AppendHex(p, reinterpret_cast<unsigned long long>(er->ExceptionAddress));
                p = AppendStr(p, " tid=");
                p = AppendDec(p, GetCurrentThreadId());
                if (er->NumberParameters >= 2) {
                    p = AppendStr(p, " access=");
                    p = AppendHex(p, static_cast<unsigned long long>(er->ExceptionInformation[1]));
                }
                p = AppendStr(p, "\n");
            }

            if (info && info->ContextRecord) {
                const CONTEXT* c = info->ContextRecord;
                p = AppendReg(p, "rip", c->Rip);
                p = AppendReg(p, "rsp", c->Rsp);
                p = AppendReg(p, "rbp", c->Rbp);
                p = AppendReg(p, "rax", c->Rax);
                p = AppendReg(p, "rbx", c->Rbx);
                p = AppendReg(p, "rcx", c->Rcx);
                p = AppendReg(p, "rdx", c->Rdx);
                p = AppendReg(p, "rsi", c->Rsi);
                p = AppendReg(p, "rdi", c->Rdi);
                p = AppendStr(p, "\n");
                p = AppendReg(p, "r8", c->R8);
                p = AppendReg(p, "r9", c->R9);
                p = AppendReg(p, "r10", c->R10);
                p = AppendReg(p, "r11", c->R11);
                p = AppendReg(p, "r12", c->R12);
                p = AppendReg(p, "r13", c->R13);
                p = AppendReg(p, "r14", c->R14);
                p = AppendReg(p, "r15", c->R15);
                p = AppendStr(p, "\n");
            }
            WriteAll(file, buf, static_cast<DWORD>(p - buf));

            if (info && info->ContextRecord) {
                const CONTEXT* c = info->ContextRecord;
                for (int i = 0; i < 12; ++i) {
                    uintptr_t v = 0;
                    __try {
                        v = *reinterpret_cast<uintptr_t*>(c->Rsp + i * sizeof(uintptr_t));
                    }
                    __except (EXCEPTION_EXECUTE_HANDLER) { v = 0; }
                    char sb[64];
                    char* s = sb;
                    s = AppendStr(s, "  [rsp+");
                    s = AppendDec(s, static_cast<unsigned long long>(i * sizeof(uintptr_t)));
                    s = AppendStr(s, "] ");
                    s = AppendHex(s, v);
                    s = AppendStr(s, "\n");
                    WriteAll(file, sb, static_cast<DWORD>(s - sb));
                }
            }

            WriteBeats(file);

            FlushFileBuffers(file);
            CloseHandle(file);
        }

        static uintptr_t ReturnAddrFromStack(const CONTEXT* c) {
            uintptr_t ra = 0;
            __try {
                ra = *reinterpret_cast<uintptr_t*>(c->Rsp);
            }
            __except (EXCEPTION_EXECUTE_HANDLER) { ra = 0; }
            return ra;
        }

        static bool IsTargetCrash(EXCEPTION_POINTERS* info, uintptr_t* siteOut) {
            if (!info || !info->ExceptionRecord || !info->ContextRecord) return false;
            if (info->ExceptionRecord->ExceptionCode != EXCEPTION_ACCESS_VIOLATION) return false;

            if (!g_clientBase) {
                g_clientBase = reinterpret_cast<uintptr_t>(GetModuleHandleA("client.dll"));
            }
            if (!g_clientBase) return false;

            const uintptr_t addr = reinterpret_cast<uintptr_t>(info->ExceptionRecord->ExceptionAddress);
            const uintptr_t rip = static_cast<uintptr_t>(info->ContextRecord->Rip);
            const uintptr_t ret = ReturnAddrFromStack(info->ContextRecord);

            const uintptr_t siteLo = g_clientBase + 0x754790;
            const uintptr_t siteHi = g_clientBase + 0x7547e0;
            const uintptr_t callLo = g_clientBase + 0x76cfc0;
            const uintptr_t callHi = g_clientBase + 0x76cfe0;

            if (addr >= siteLo && addr < siteHi) { *siteOut = addr; return true; }
            if ((addr == 0 || rip == 0) && ret >= callLo && ret < callHi) { *siteOut = ret; return true; }
            return false;
        }

        static LONG WINAPI OnFirstChance(EXCEPTION_POINTERS* info) {
            uintptr_t site = 0;
            if (IsTargetCrash(info, &site)) {
                WriteReport(info, "TARGETED-FIRSTCHANCE");
            }
            return EXCEPTION_CONTINUE_SEARCH;
        }

        static LONG WINAPI OnUnhandled(EXCEPTION_POINTERS* info) {
            WriteReport(info, "CRASH");

            if (g_prevFilter && g_prevFilter != &OnUnhandled) {
                return g_prevFilter(info);
            }
            return EXCEPTION_CONTINUE_SEARCH;
        }
    }

    void Install() {
        for (LONG i = 0; i < kBeatCount; ++i) {
            g_beats[i].tick = 0;
            g_beats[i].tid = 0;
            g_beats[i].a = 0;
            g_beats[i].b = 0;
            g_beats[i].tag[0] = '\0';
        }
        InterlockedExchange(&g_beatPos, 0);
        InterlockedExchange(&g_writing, 0);

        g_clientBase = reinterpret_cast<uintptr_t>(GetModuleHandleA("client.dll"));

        if (!g_prevFilter) g_prevFilter = SetUnhandledExceptionFilter(&OnUnhandled);
        if (!g_vehHandle) g_vehHandle = AddVectoredExceptionHandler(1, &OnFirstChance);

        Beat("crash.install");
    }

    void Shutdown() {
        if (g_vehHandle) {
            RemoveVectoredExceptionHandler(g_vehHandle);
            g_vehHandle = nullptr;
        }
        if (g_prevFilter) {
            SetUnhandledExceptionFilter(g_prevFilter);
            g_prevFilter = nullptr;
        }
    }

    void Beat(const char* tag, unsigned long long a, unsigned long long b) {
        const LONG idx = (InterlockedIncrement(&g_beatPos) - 1) & kBeatMask;
        BeatEntry& e = g_beats[idx];
        e.tid = GetCurrentThreadId();
        e.a = a;
        e.b = b;
        CopyTag(e.tag, tag);
        e.tick = GetTickCount64();
    }
}
