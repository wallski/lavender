#include "pch.h"
#include "doli_indicators.h"
#include "../../../diagnostics/Log.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

// A small, self-contained port of the "detected" flash in Doliprane's ui/indicators.cpp.
// The source watched feat::Hud's counters every frame and turned a tag green for ind_detected_cs
// when a feature fired; here the feature calls fire() directly, so there is no Hud dependency and
// no per-frame polling.  Timing uses steady_clock (not ImGui::GetTime()) because fire() is called
// from the create_move thread while render() runs on the render thread.

namespace Doli::Indicators {
namespace {

    using Clock = std::chrono::steady_clock;

    struct Entry {
        std::string tag;                 // display text (canonicalised when known)
        Clock::time_point fired{};       // steady_clock timestamp of the fire
        float duration = 1.5f;           // seconds to stay on screen
        int order = -1;                  // index into kTagOrder, -1 for a custom string
    };

    constexpr size_t kMaxActive = 16;

    static std::mutex g_mtx;
    static std::vector<Entry> g_active;
    static IndicatorsSettings g_settings;

    // The source's lower-case names (kNames[] / the "long" feature names) mapped to kTagOrder.
    static const char* kAliases[kTagCount] = {
        "edgebug", "pixelsurf", "jumpbug", "minijump", "longjump", "edgejump",
        "bhop", "autostrafe", "crouchhop", "quickstop", "fastladder", "moonwalk",
    };

    // Lower-case, keep only letters/digits: "edge bug" -> "edgebug", "EB" -> "eb", "PX" -> "px".
    void keyOf(const char* s, char* out, size_t n) {
        size_t j = 0;
        for (; s && *s && j + 1 < n; ++s) {
            unsigned char c = static_cast<unsigned char>(*s);
            if (c >= 'A' && c <= 'Z') c = static_cast<unsigned char>(c + 32);
            if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'))
                out[j++] = static_cast<char>(c);
        }
        out[j] = '\0';
    }

    // -1 when the string is not one of ours.
    int tagIndex(const char* tag) {
        if (!tag || !*tag) return -1;
        char key[64];
        keyOf(tag, key, sizeof(key));
        // "ps" is the source's pixel-surf tag; the canonical display here is "PX".
        if (!std::strcmp(key, "ps")) return 1;
        for (int i = 0; i < kTagCount; ++i) {
            char canon[64];
            keyOf(kTagOrder[i], canon, sizeof(canon));
            if (!std::strcmp(key, canon)) return i;
            char alias[64];
            keyOf(kAliases[i], alias, sizeof(alias));
            if (!std::strcmp(key, alias)) return i;
        }
        return -1;
    }

    const char* displayFor(const char* tag, int& index) {
        index = tagIndex(tag);
        return index >= 0 ? kTagOrder[index] : tag;
    }

    float opacityOf(const Entry& e, float elapsed, const IndicatorsSettings& s) {
        const float fade = std::max(0.02f, s.fade);
        const float in  = std::clamp(elapsed / fade, 0.f, 1.f);
        const float out = std::clamp((e.duration - elapsed) / fade, 0.f, 1.f);
        return std::clamp(s.alpha, 0.f, 1.f) * std::min(in, out);
    }

} // namespace

    IndicatorsSettings& indicatorsSettings() { return g_settings; }

    void fire(const char* tag, float durationSec) {
        if (!tag || !*tag) return;
        const IndicatorsSettings& s = g_settings;
        if (!s.enabled) return;

        int index = -1;
        const char* display = displayFor(tag, index);
        if (index >= 0 && !s.show[index]) return;

        const float duration = durationSec > 0.f ? durationSec : s.duration;
        if (duration <= 0.f) return;

        const Clock::time_point now = Clock::now();
        std::lock_guard<std::mutex> l(g_mtx);
        // A repeated hit restarts the same tag instead of piling up copies.
        for (Entry& e : g_active) {
            if (e.tag == display) {
                e.fired = now;
                e.duration = duration;
                e.order = index;
                return;
            }
        }
        if (g_active.size() >= kMaxActive)
            g_active.erase(g_active.begin()); // drop the oldest
        Entry e;
        e.tag = display;
        e.fired = now;
        e.duration = duration;
        e.order = index;
        g_active.push_back(std::move(e));
    }

    void render() {
        const IndicatorsSettings& s = g_settings;
        if (!s.enabled || !ImGui::GetDrawListSharedData()) return;
        ImDrawList* dl = ImGui::GetBackgroundDrawList();
        if (!dl) return;

        const Clock::time_point now = Clock::now();

        // Prune expired tags under the lock, then draw from a copy (no lock held over ImGui calls).
        std::vector<Entry> list;
        {
            std::lock_guard<std::mutex> l(g_mtx);
            for (auto it = g_active.begin(); it != g_active.end();) {
                const double age = std::chrono::duration<double>(now - it->fired).count();
                if (age >= static_cast<double>(it->duration))
                    it = g_active.erase(it);
                else {
                    list.push_back(*it);
                    ++it;
                }
            }
        }
        if (list.empty()) return;

        const ImVec2 screen = ImGui::GetIO().DisplaySize;
        const float fs = static_cast<float>(std::clamp(s.fontSize, 8, 64));
        ImFont* font = ImGui::GetFont();

        // -1 = default: just right of the crosshair, a little above it (screen centre-right).
        const float ax = std::floor(s.x < 0.f ? screen.x * 0.62f : s.x);
        const float ay = std::floor(s.y < 0.f ? screen.y * 0.42f : s.y);
        const float rowStep = std::max(4.f, s.spacing);

        int row = 0;
        for (const Entry& e : list) {
            const float elapsed = static_cast<float>(std::chrono::duration<double>(now - e.fired).count());
            const float a = opacityOf(e, elapsed, s);
            if (a <= 0.002f) continue;

            const int aa = std::clamp(static_cast<int>(a * 255.f + 0.5f), 0, 255);
            const ImU32 outline = IM_COL32(0, 0, 0, aa);
            const ImU32 col = IM_COL32(std::clamp(s.colorR, 0, 255), std::clamp(s.colorG, 0, 255),
                                       std::clamp(s.colorB, 0, 255), aa);
            const float x = ax;
            const float y = ay + static_cast<float>(row) * rowStep;

            // The source's depth_text(): four diagonal copies then the text itself.
            dl->AddText(font, fs, ImVec2(x + 1.f, y + 1.f), outline, e.tag.c_str());
            dl->AddText(font, fs, ImVec2(x - 1.f, y - 1.f), outline, e.tag.c_str());
            dl->AddText(font, fs, ImVec2(x + 1.f, y - 1.f), outline, e.tag.c_str());
            dl->AddText(font, fs, ImVec2(x - 1.f, y + 1.f), outline, e.tag.c_str());
            dl->AddText(font, fs, ImVec2(x, y), col, e.tag.c_str());
            ++row;
        }
    }

    void clear() {
        std::lock_guard<std::mutex> l(g_mtx);
        g_active.clear();
    }

} // namespace Doli::Indicators
