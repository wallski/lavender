#pragma once
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include "Log.h"

namespace Perf {

    enum class Slot : int {
        Self = 0,
        Present,
        Gpu,
        Chams,
        Sort,
        Glow,
        Lagcomp,
        Systems,
        ImGui,
        Esp,
        World,
        Tracer,
        Death,
        Enemies,
        Count
    };

    namespace detail {

        struct Bucket {
            long long ticks = 0;
            int calls = 0;
        };

        struct State {
            Bucket buckets[(int)Slot::Count] = {};
            long long frameTicks = 0;
            long long lastFrameTick = 0;
            long long windowTicks = 0;
            int frames = 0;
        };

        inline const char* const kNames[(int)Slot::Count] = {
            "self", "present", "gpu", "chams", "sort", "glow", "lagcomp",
            "systems", "imgui", "esp", "world", "tracer", "death", "enemies"
        };

        inline const bool kShowCalls[(int)Slot::Count] = {
            false, false, false, false, true, false, false,
            false, false, false, false, true, true, false
        };

        inline State& Get() {
            static State state;
            return state;
        }

        inline long long Now() {
            return (long long)std::chrono::steady_clock::now().time_since_epoch().count();
        }

        inline double ToMillis(long long ticks) {
            return (double)ticks * (double)std::chrono::steady_clock::period::num * 1000.0
                / (double)std::chrono::steady_clock::period::den;
        }

        inline double MillisPerFrame(long long ticks, int frames) {
            if (frames <= 0) return 0.0;
            return ToMillis(ticks) / (double)frames;
        }

        inline void Reset(State& state) {
            for (int i = 0; i < (int)Slot::Count; ++i) state.buckets[i] = {};
            state.frameTicks = 0;
            state.frames = 0;
        }
    }

    inline long long Now() { return detail::Now(); }

    inline void Add(Slot slot, long long ticks) {
        detail::Bucket& bucket = detail::Get().buckets[(int)slot];
        bucket.ticks += ticks;
        bucket.calls += 1;
    }

    inline void AddMillis(Slot slot, double ms) {
        const double ticksPerMs = (double)std::chrono::steady_clock::period::den
            / (1000.0 * (double)std::chrono::steady_clock::period::num);

        detail::Bucket& bucket = detail::Get().buckets[(int)slot];
        bucket.ticks += (long long)(ms * ticksPerMs);
        bucket.calls += 1;
    }

    class Scope {
    public:
        explicit Scope(Slot slot) : m_slot(slot), m_start(detail::Now()) {}
        ~Scope() { Add(m_slot, detail::Now() - m_start); }

        Scope(const Scope&) = delete;
        Scope& operator=(const Scope&) = delete;

    private:
        Slot m_slot;
        long long m_start;
    };

    inline void Frame() {
        detail::State& state = detail::Get();
        const long long now = detail::Now();

        if (state.lastFrameTick != 0) {
            state.frameTicks += now - state.lastFrameTick;
        }
        state.lastFrameTick = now;
        state.frames++;
    }

    inline void Tick() {
        detail::State& state = detail::Get();
        if (state.frames <= 0) return;

        const long long now = detail::Now();
        if (state.windowTicks == 0) state.windowTicks = now;

        if (detail::ToMillis(now - state.windowTicks) < 5000.0) return;

        const double frameMs = detail::MillisPerFrame(state.frameTicks, state.frames);
        if (frameMs < 12.0) {
            state.windowTicks = now;
            detail::Reset(state);
            return;
        }

        int fps = (int)(1000.0 / (frameMs > 0.0 ? frameMs : 1.0));

        char line[512] = {};
        int written = _snprintf_s(line, sizeof(line), _TRUNCATE,
            "[Lavender] Perf: %d fps (%0.1fms)", fps, frameMs);

        for (int i = 0; i < (int)Slot::Count && written > 0; ++i) {
            const double ms = detail::MillisPerFrame(state.buckets[i].ticks, state.frames);
            if (ms < 0.02 && state.buckets[i].calls == 0) continue;

            written += _snprintf_s(line + written, sizeof(line) - written, _TRUNCATE,
                " %s %0.2f", detail::kNames[i], ms);

            if (written > 0 && detail::kShowCalls[i]) {
                written += _snprintf_s(line + written, sizeof(line) - written, _TRUNCATE,
                    "/%d", state.buckets[i].calls);
            }
        }

        if (written > 0) LogFile("%s\n", line);

        state.windowTicks = now;
        detail::Reset(state);
    }
}