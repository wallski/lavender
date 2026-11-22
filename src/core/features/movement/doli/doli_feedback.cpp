#include "pch.h"
#include "doli_feedback.h"
#include "../../../diagnostics/Log.h"

#include <mmsystem.h>
#pragma comment(lib, "winmm.lib")

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <deque>
#include <mutex>
#include <string>
#include <vector>

// Self-contained port of the sound half of hitfx.cpp and the chat half of chat.cpp.
// The source played "play <csgo sound path>" through the engine and printed chat lines by
// resolving two client.dll functions on the game's main thread.  Nova has neither hook, so:
//   - PlaySoundA plays either an optional real .wav (SND_FILENAME) or a small generated PCM tone
//     (SND_MEMORY) whose amplitude carries the requested volume.  The CS:GO paths in kSoundPaths
//     are VPK/engine paths, not files on disk, so they cannot be handed to PlaySoundA directly;
//     each type index maps to a distinct tone and the path is still tried as "<path>.wav" first.
//   - the chat line is logged through Log() (prefixed like the source's "doliprane >> ...").

namespace Doli::Feedback {
namespace {

    constexpr int kSampleRate = 22050;
    constexpr float kPi = 3.14159265358979323846f;
    constexpr int kBufferPool = 4; // enough for rapid hits while an async sound is still playing

    struct Tone {
        std::vector<char> bytes;
    };
    static Tone g_pool[kBufferPool];
    static std::atomic<unsigned> g_rotation{0};
    static std::mutex g_soundMtx;

    static std::mutex g_chatMtx;
    static std::deque<std::string> g_chatLines;
    static constexpr size_t kMaxChatLines = 8;

    static FeedbackSettings g_settings;

    void put16(char* p, uint16_t v) {
        p[0] = static_cast<char>(v & 0xff);
        p[1] = static_cast<char>((v >> 8) & 0xff);
    }
    void put32(char* p, uint32_t v) {
        for (int i = 0; i < 4; ++i)
            p[i] = static_cast<char>((v >> (8 * i)) & 0xff);
    }

    int frequencyOf(int type) {
        static const int kFreq[kSoundCount] = {
            880, 1046, 1318, 1760, 660, 1000, 1200, 900, 1500, 700, 2000, 1600, 520, 300, 2400,
        };
        return kFreq[std::clamp(type, 0, kSoundCount - 1)];
    }

    float durationOf(int type) {
        // The clicks/casings/popcan are short; bells and the nvg tone ring a little longer.
        switch (type) {
        case 1: case 4: case 8: case 9: case 12: return 0.22f;
        default: return 0.10f;
        }
    }

    // Build a 16-bit mono PCM WAV in memory. Its amplitude is the volume, so PlaySoundA honours
    // the volume argument without touching the system mixer.
    void makeTone(Tone& t, int freq, float seconds, float volume01) {
        const int samples = std::max(1, static_cast<int>(kSampleRate * seconds));
        const int dataBytes = samples * 2;
        t.bytes.assign(44 + static_cast<size_t>(dataBytes), 0);
        char* b = t.bytes.data();

        std::memcpy(b, "RIFF", 4);
        put32(b + 4, static_cast<uint32_t>(36 + dataBytes));
        std::memcpy(b + 8, "WAVE", 4);
        std::memcpy(b + 12, "fmt ", 4);
        put32(b + 16, 16);
        put16(b + 20, 1); // PCM
        put16(b + 22, 1); // mono
        put32(b + 24, kSampleRate);
        put32(b + 28, kSampleRate * 2); // byte rate
        put16(b + 32, 2);               // block align
        put16(b + 34, 16);              // bits per sample
        std::memcpy(b + 36, "data", 4);
        put32(b + 40, static_cast<uint32_t>(dataBytes));

        const float amp = 32767.f * std::clamp(volume01, 0.f, 1.f) * 0.85f;
        for (int i = 0; i < samples; ++i) {
            const float time = static_cast<float>(i) / kSampleRate;
            // 5 ms attack, exponential decay: no click at the start or the end.
            const float env = std::min(1.f, time / 0.005f) * std::exp(-time * 18.f);
            const float s = std::sin(2.f * kPi * static_cast<float>(freq) * time) * amp * env;
            put16(b + 44 + i * 2, static_cast<uint16_t>(static_cast<int16_t>(std::lround(s))));
        }
    }

    void playNow(int type, float volume) {
        const FeedbackSettings& s = g_settings;
        if (!s.soundEnabled) return;
        type = std::clamp(type, 0, kSoundCount - 1);
        const float vol = std::clamp(volume, 0.f, 100.f) / 100.f;

        std::lock_guard<std::mutex> l(g_soundMtx);
        // 1) An explicit external .wav wins (the "custom" choice in the source is index 5).
        if (s.customWav[0] && PlaySoundA(s.customWav, nullptr, SND_FILENAME | SND_ASYNC))
            return;
        // 2) An extracted CS:GO sound dropped next to the game exe, named after the source's path.
        if (type != kSoundCustom && kSoundPaths[type]) {
            char file[260];
            std::snprintf(file, sizeof(file), "%s.wav", kSoundPaths[type]);
            if (PlaySoundA(file, nullptr, SND_FILENAME | SND_ASYNC))
                return;
        }
        // 3) Generated tone. The buffers are static and rotated so SND_ASYNC never reads freed
        //    memory, and a quick second hit cannot overwrite the sample still being played.
        Tone& t = g_pool[g_rotation.fetch_add(1, std::memory_order_relaxed) % kBufferPool];
        makeTone(t, frequencyOf(type), durationOf(type), vol);
        PlaySoundA(t.bytes.data(), nullptr, SND_MEMORY | SND_ASYNC);
    }

    bool sameKind(const char* a, const char* b) {
        while (*a && *b) {
            unsigned char ca = static_cast<unsigned char>(*a), cb = static_cast<unsigned char>(*b);
            if (ca >= 'A' && ca <= 'Z') ca = static_cast<unsigned char>(ca + 32);
            if (cb >= 'A' && cb <= 'Z') cb = static_cast<unsigned char>(cb + 32);
            if (ca != cb) return false;
            ++a; ++b;
        }
        return *a == *b;
    }

    void postChat(const char* what, float speed) {
        char text[160];
        if (speed > 0.f)
            std::snprintf(text, sizeof(text), "doliprane >> %s (%d u/s)", what, static_cast<int>(std::lround(speed)));
        else
            std::snprintf(text, sizeof(text), "doliprane >> %s", what);

        {
            std::lock_guard<std::mutex> l(g_chatMtx);
            if (g_chatLines.size() >= kMaxChatLines)
                g_chatLines.pop_front();
            g_chatLines.push_back(text);
        }
        // Nova has no engine chat print helper: log it instead (see the report).
        Log("[doli feedback] chat (log only): %s", text);
    }

} // namespace

    FeedbackSettings& feedbackSettings() { return g_settings; }

    void playHitSound(int type, float volume) { playNow(type, volume); }
    void playEdgeSound(int type, float volume) { playNow(type, volume); }

    void onEdgeBugHit(float speed) {
        const FeedbackSettings& s = g_settings;
        if (s.edgeSound) playEdgeSound(s.edgeSoundType, s.edgeVolume);
        if (s.chatEnabled) postChat("edge bug", speed);
    }

    void onPixelSurfHit(float speed) {
        const FeedbackSettings& s = g_settings;
        if (s.edgeSound) playEdgeSound(s.edgeSoundType, s.edgeVolume);
        if (s.chatEnabled) postChat("pixel surf", speed);
    }

    void onJumpBugHit(float speed) {
        const FeedbackSettings& s = g_settings;
        if (s.edgeSound) playEdgeSound(s.edgeSoundType, s.edgeVolume);
        if (s.chatEnabled) postChat("jump bug", speed);
    }

    void fire(const char* kind) {
        if (!kind) return;
        const FeedbackSettings& s = g_settings;
        if (sameKind(kind, "hit")) {
            if (s.hitSound) playHitSound(s.hitSoundType, s.hitVolume);
        } else if (sameKind(kind, "edgebug") || sameKind(kind, "edge bug")) {
            onEdgeBugHit();
        } else if (sameKind(kind, "pixelsurf") || sameKind(kind, "pixel surf") || sameKind(kind, "ps")) {
            onPixelSurfHit();
        } else if (sameKind(kind, "jumpbug") || sameKind(kind, "jump bug")) {
            onJumpBugHit();
        }
    }

    void chatLine(const char* message) {
        if (!message || !*message) return;
        {
            std::lock_guard<std::mutex> l(g_chatMtx);
            if (g_chatLines.size() >= kMaxChatLines)
                g_chatLines.pop_front();
            g_chatLines.push_back(message);
        }
        Log("[doli feedback] chat (log only): %s", message);
    }

    void render() {
        // Nothing to draw: Nova has no in-game chat surface. Kept so callers can add a hook later.
    }

    void clear() {
        std::lock_guard<std::mutex> l(g_chatMtx);
        g_chatLines.clear();
    }

} // namespace Doli::Feedback
