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

        constexpr LONG kBeatCount = 256;
        constexpr LONG kBeatMask = kBeatCount - 1;

        static BeatEntry g_beats[kBeatCount];
        static volatile LONG g_beatPos = 0;
        static volatile LONG g_writing = 0;

        static LPTOP_LEVEL_EXCEPTION_FILTER g_prevFilter = nullptr;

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

        static LONG WINAPI OnUnhandled(EXCEPTION_POINTERS* info) {
            if (InterlockedExchange(&g_writing, 1) == 0) {
                HANDLE file = OpenLogFile();
                if (file != INVALID_HANDLE_VALUE) {
                    if (info && info->ExceptionRecord) {
                        char buf[2048];
                        char* p = buf;
                        p = AppendStr(p, "CRASH code=");
                        p = AppendHex(p, info->ExceptionRecord->ExceptionCode);
                        p = AppendStr(p, " addr=");
                        p = AppendHex(p, reinterpret_cast<unsigned long long>(
                            info->ExceptionRecord->ExceptionAddress));
                        p = AppendStr(p, " tid=");
                        p = AppendDec(p, GetCurrentThreadId());
                        if (info->ExceptionRecord->NumberParameters >= 2) {
                            p = AppendStr(p, " access=");
                            p = AppendHex(p, static_cast<unsigned long long>(
                                info->ExceptionRecord->ExceptionInformation[1]));
                        }
                        p = AppendStr(p, "\n");
                        WriteAll(file, buf, static_cast<DWORD>(p - buf));
                    }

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

                    FlushFileBuffers(file);
                    CloseHandle(file);
                }
            }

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

        if (!g_prevFilter) g_prevFilter = SetUnhandledExceptionFilter(&OnUnhandled);

        Beat("crash.install");
    }

    void Shutdown() {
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
