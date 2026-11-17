#include "pch.h"
#include "Spotify.h"
#include "../../../diagnostics/Log.h"
#include "../../../../render/Renderer.h"
#include "imgui.h"
#include "imgui_internal.h"
#include <atomic>
#include <mutex>
#include <cstring>
#include <cstdio>

#include <winrt/base.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Media.Control.h>

#pragma comment(lib, "windowsapp.lib")
#pragma comment(lib, "ole32.lib")

namespace Spotify {

    namespace {

        using namespace std::chrono_literals;
        namespace wf = winrt::Windows::Foundation;
        namespace media = winrt::Windows::Media::Control;
        using PlaybackStatus = winrt::Windows::Media::Control::GlobalSystemMediaTransportControlsSessionPlaybackStatus;

        template <typename T>
        bool WaitForAsync(const wf::IAsyncOperation<T>& operation, uint32_t timeoutMs) {
            if (!operation) return false;

            const uint32_t steps = timeoutMs / 10;
            for (uint32_t i = 0; i < steps; i++) {
                if (operation.Status() != wf::AsyncStatus::Started) break;
                Sleep(10);
            }

            return operation.Status() == wf::AsyncStatus::Completed;
        }

        struct Snapshot {
            char title[192] = {};
            char artist[192] = {};
            int playing = 0;
            double position = 0.0;
            double duration = 0.0;
            int64_t updatedMs = 0;
            bool hasTrack = false;
        };

        std::mutex g_snapshotMutex;
        Snapshot g_snapshot;

        std::atomic<bool> g_running{ false };
        std::thread g_worker;

        volatile LONG g_enabled = 0;
        volatile LONG g_renderWaitLog = 0;
        volatile LONG g_renderLog = 0;
        float g_accent[4] = { 0.12f, 0.73f, 0.33f, 1.0f };
        float g_position[2] = { -1.0f, -1.0f };
        float g_backgroundOpacity = 0.78f;
        float g_cornerRadius = 6.0f;
        volatile LONG g_showProgress = 1;
        volatile LONG g_showTime = 1;
        volatile LONG g_showArtist = 1;

        bool g_dragging = false;
        ImVec2 g_dragOffset(0.0f, 0.0f);

        int64_t NowMs() {
            return std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now().time_since_epoch()).count();
        }

        void CopyString(const winrt::hstring& source, char* destination, size_t size) {
            if (size == 0) return;
            destination[0] = '\0';
            if (source.empty()) return;

            const std::string narrow = winrt::to_string(source);
            strncpy_s(destination, size, narrow.c_str(), _TRUNCATE);
        }

        bool IsSpotifySession(const media::GlobalSystemMediaTransportControlsSession& session) {
            try {
                std::wstring id = session.SourceAppUserModelId().c_str();
                for (wchar_t& ch : id) {
                    if (ch >= L'A' && ch <= L'Z') ch = static_cast<wchar_t>(ch - L'A' + L'a');
                }
                return id.find(L"spotify") != std::wstring::npos;
            }
            catch (...) {
                return false;
            }
        }

        void PollLoop() {
            Log("[Lavender] Spotify: polling thread entered\n");

            try {
                winrt::init_apartment(winrt::apartment_type::multi_threaded);
                Log("[Lavender] Spotify: apartment ready\n");
            }
            catch (const winrt::hresult_error& error) {
                Log("[Lavender] Spotify: apartment FAILED 0x%08X %s\n",
                    static_cast<unsigned>(error.code()), winrt::to_string(error.message()).c_str());
                return;
            }
            catch (...) {
                Log("[Lavender] Spotify: apartment FAILED (unknown)\n");
                return;
            }

            media::GlobalSystemMediaTransportControlsSessionManager manager{ nullptr };
            std::string lastState;
            int managerAttempts = 0;

            while (g_running.load()) {
                std::string state = "no-session";
                Snapshot snapshot;

                try {
                    if (!manager) {
                        if (managerAttempts < 3) {
                            Log("[Lavender] Spotify: requesting session manager (attempt %d)\n",
                                managerAttempts + 1);
                        }

                        const auto request = media::GlobalSystemMediaTransportControlsSessionManager::RequestAsync();
                        if (WaitForAsync(request, 8000)) {
                            manager = request.GetResults();
                            if (manager) {
                                Log("[Lavender] Spotify: session manager acquired\n");
                            }
                        }
                        else if (managerAttempts < 3) {
                            Log("[Lavender] Spotify: session manager request timed out\n");
                        }
                        managerAttempts++;
                    }

                    media::GlobalSystemMediaTransportControlsSession session{ nullptr };
                    if (manager) {
                        session = manager.GetCurrentSession();

                        const auto sessions = manager.GetSessions();
                        const uint32_t count = sessions ? sessions.Size() : 0;

                        media::GlobalSystemMediaTransportControlsSession spotifySession{ nullptr };
                        media::GlobalSystemMediaTransportControlsSession playingSession{ nullptr };
                        media::GlobalSystemMediaTransportControlsSession anySession{ nullptr };

                        for (uint32_t i = 0; i < count; i++) {
                            const auto candidate = sessions.GetAt(i);
                            if (!candidate) continue;

                            if (!anySession) anySession = candidate;

                            const auto info = candidate.GetPlaybackInfo();
                            const bool playing = info && info.PlaybackStatus() == PlaybackStatus::Playing;
                            if (playing && !playingSession) playingSession = candidate;

                            if (IsSpotifySession(candidate) && (!spotifySession || playing)) {
                                spotifySession = candidate;
                            }
                        }

                        if (spotifySession) session = spotifySession;
                        else if (!session) session = playingSession ? playingSession : anySession;
                    }

                    if (session) {
                        const auto propertiesRequest = session.TryGetMediaPropertiesAsync();
                        media::GlobalSystemMediaTransportControlsSessionMediaProperties properties{ nullptr };
                        if (WaitForAsync(propertiesRequest, 5000)) {
                            properties = propertiesRequest.GetResults();
                        }
                        const auto playback = session.GetPlaybackInfo();
                        const auto timeline = session.GetTimelineProperties();

                        if (!properties) {
                            state = "no-properties";
                        }
                        else {
                            CopyString(properties.Title(), snapshot.title, sizeof(snapshot.title));
                            CopyString(properties.Artist(), snapshot.artist, sizeof(snapshot.artist));

                            snapshot.playing = (playback && playback.PlaybackStatus() == PlaybackStatus::Playing) ? 1 : 0;

                            const double start = static_cast<double>(timeline.StartTime().count()) / 10000000.0;
                            const double end = static_cast<double>(timeline.EndTime().count()) / 10000000.0;
                            const double current = static_cast<double>(timeline.Position().count()) / 10000000.0;

                            snapshot.position = current - start;
                            snapshot.duration = end - start;
                            if (snapshot.duration < 0.0) snapshot.duration = 0.0;
                            snapshot.updatedMs = NowMs();
                            snapshot.hasTrack = snapshot.title[0] != '\0';

                            state = std::string(snapshot.playing ? "playing" : "paused") + "|"
                                + snapshot.title + "|" + snapshot.artist;
                        }
                    }
                }
                catch (const winrt::hresult_error& error) {
                    manager = nullptr;
                    snapshot = Snapshot{};
                    state = "error:" + winrt::to_string(error.message());
                    if (state != lastState) {
                        Log("[Lavender] Spotify: error 0x%08X %s\n",
                            static_cast<unsigned>(error.code()), winrt::to_string(error.message()).c_str());
                    }
                }
                catch (...) {
                    manager = nullptr;
                    snapshot = Snapshot{};
                    state = "error:unknown";
                    if (state != lastState) {
                        Log("[Lavender] Spotify: unknown error\n");
                    }
                }

                {
                    std::lock_guard<std::mutex> lock(g_snapshotMutex);
                    g_snapshot = snapshot;
                }

                if (state != lastState) {
                    lastState = state;
                    if (snapshot.hasTrack) {
                        Log("[Lavender] Spotify: %s \"%s\" by \"%s\"\n",
                            snapshot.playing ? "playing" : "paused", snapshot.title, snapshot.artist);
                    }
                    else if (state == "no-session") {
                        Log("[Lavender] Spotify: no active media session\n");
                    }
                    else if (state == "no-properties") {
                        Log("[Lavender] Spotify: media properties unavailable\n");
                    }
                }

                for (int i = 0; i < 10 && g_running.load(); ++i) {
                    std::this_thread::sleep_for(60ms);
                }
            }

            winrt::uninit_apartment();
        }

        bool PointerOverMenu(const ImVec2& position) {
            ImGuiWindow* menu = ImGui::FindWindowByName("##lavender_root");
            if (!menu || !menu->WasActive) return false;
            return position.x >= menu->Pos.x && position.x <= menu->Pos.x + menu->Size.x
                && position.y >= menu->Pos.y && position.y <= menu->Pos.y + menu->Size.y;
        }

        void ClampPosition(float& x, float& y, float width, float height) {
            const ImVec2 display = ImGui::GetIO().DisplaySize;
            if (x < 0.0f) x = 0.0f;
            if (y < 0.0f) y = 0.0f;
            if (x > display.x - width) x = display.x - width;
            if (y > display.y - height) y = display.y - height;
            if (x < 0.0f) x = 0.0f;
            if (y < 0.0f) y = 0.0f;
        }

        void UpdateDrag(float x, float y, float width, float height) {
            const ImGuiIO& io = ImGui::GetIO();
            const ImVec2 mouse = io.MousePos;

            if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) g_dragging = false;

            const bool hovered = mouse.x >= x && mouse.x <= x + width
                && mouse.y >= y && mouse.y <= y + height;

            const bool popupOpen = ImGui::IsPopupOpen(nullptr,
                ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);

            if (!g_dragging && hovered && !popupOpen && !PointerOverMenu(mouse)
                && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                g_dragging = true;
                g_dragOffset = ImVec2(mouse.x - x, mouse.y - y);
            }

            if (!g_dragging) return;

            float nextX = mouse.x - g_dragOffset.x;
            float nextY = mouse.y - g_dragOffset.y;
            ClampPosition(nextX, nextY, width, height);

            g_position[0] = nextX;
            g_position[1] = nextY;
        }

        void FormatTime(double seconds, char* out, size_t size) {
            if (seconds < 0.0) seconds = 0.0;
            const int total = static_cast<int>(seconds + 0.5);
            sprintf_s(out, size, "%d:%02d", total / 60, total % 60);
        }

        std::string Truncate(const char* text, float maxWidth) {
            std::string value = text ? text : "";
            if (maxWidth <= 0.0f) return std::string();
            if (ImGui::CalcTextSize(value.c_str()).x <= maxWidth) return value;

            while (!value.empty()) {
                value.pop_back();
                const std::string candidate = value + "...";
                if (ImGui::CalcTextSize(candidate.c_str()).x <= maxWidth) return candidate;
            }
            return "...";
        }
    }

    bool Initialize() {
        if (g_running.exchange(true)) return true;

        g_worker = std::thread(&PollLoop);
        Log("[Lavender] Spotify: polling thread started\n");
        return true;
    }

    void Shutdown() {
        if (!g_running.exchange(false)) return;

        if (g_worker.joinable()) g_worker.join();

        g_dragging = false;
    }

    void Render() {
        if (g_enabled == 0) return;

        ImDrawList* drawList = ImGui::GetBackgroundDrawList();
        if (!drawList) return;

        Snapshot snapshot;
        {
            std::lock_guard<std::mutex> lock(g_snapshotMutex);
            snapshot = g_snapshot;
        }
        if (!snapshot.hasTrack) {
            if (InterlockedExchange(&g_renderWaitLog, 1) == 0) {
                Log("[Lavender] Spotify: card enabled, waiting for track data\n");
            }
            return;
        }

        double position = snapshot.position;
        if (snapshot.playing) {
            const double elapsed = static_cast<double>(NowMs() - snapshot.updatedMs) / 1000.0;
            if (elapsed > 0.0) position += elapsed;
        }
        if (snapshot.duration > 0.0 && position > snapshot.duration) position = snapshot.duration;
        if (position < 0.0) position = 0.0;

        const bool showArtist = g_showArtist != 0;
        const bool showProgress = g_showProgress != 0;
        const bool showTime = g_showTime != 0;

        const ImGuiIO& io = ImGui::GetIO();
        const float padding = 10.0f;
        const float accentWidth = 3.0f;
        const float width = 264.0f;

        const float titleHeight = ImGui::GetTextLineHeight();
        const float subHeight = ImGui::GetTextLineHeight() * 0.92f;

        float height = padding + titleHeight + 3.0f;
        if (showArtist) height += subHeight + 2.0f;
        if (showProgress) height += 7.0f;
        if (showTime) height += subHeight + 3.0f;
        height += padding - 2.0f;

        const bool hasPosition = g_position[0] >= 0.0f && g_position[1] >= 0.0f;
        float x = hasPosition ? g_position[0] : io.DisplaySize.x - width - 20.0f;
        float y = hasPosition ? g_position[1] : 20.0f;

        if (Renderer::IsMenuOpen()) {
            UpdateDrag(x, y, width, height);

            if (g_position[0] >= 0.0f && g_position[1] >= 0.0f) {
                x = g_position[0];
                y = g_position[1];
            }
        }

        ClampPosition(x, y, width, height);

        const ImVec2 positionMin(x, y);
        const ImVec2 positionMax(x + width, y + height);

        const ImU32 background = ImGui::ColorConvertFloat4ToU32(
            ImVec4(0.05f, 0.05f, 0.07f, g_backgroundOpacity));
        const ImU32 border = ImGui::ColorConvertFloat4ToU32(
            ImVec4(g_accent[0], g_accent[1], g_accent[2], 0.35f));
        const ImU32 accent = ImGui::ColorConvertFloat4ToU32(
            ImVec4(g_accent[0], g_accent[1], g_accent[2], snapshot.playing ? 1.0f : 0.45f));

        drawList->AddRectFilled(positionMin, positionMax, background, g_cornerRadius);

        if (InterlockedExchange(&g_renderLog, 1) == 0) {
            Log("[Lavender] Spotify: card rendering\n");
        }

        drawList->AddRectFilled(
            ImVec2(x + 7.0f, y + 8.0f),
            ImVec2(x + 7.0f + accentWidth, y + height - 8.0f),
            accent, accentWidth * 0.5f);

        const float textX = x + padding + accentWidth + 4.0f;
        const float textWidth = (x + width - padding) - textX;

        float textY = y + padding - 1.0f;

        const std::string title = Truncate(snapshot.title, textWidth);
        drawList->AddText(ImVec2(textX, textY), IM_COL32(240, 240, 245, 255), title.c_str());
        textY += titleHeight + 3.0f;

        if (showArtist) {
            const std::string artist = Truncate(snapshot.artist[0] ? snapshot.artist : "Unknown artist", textWidth);
            drawList->AddText(ImVec2(textX, textY), IM_COL32(175, 175, 185, 255), artist.c_str());
            textY += subHeight + 2.0f;
        }

        if (showTime) {
            char elapsed[32] = {};
            char total[32] = {};
            FormatTime(position, elapsed, sizeof(elapsed));
            FormatTime(snapshot.duration, total, sizeof(total));

            drawList->AddText(ImVec2(textX, textY), IM_COL32(175, 175, 185, 255), elapsed);

            const std::string totalLabel = std::string("/ ") + total;
            const float totalWidth = ImGui::CalcTextSize(totalLabel.c_str()).x;
            drawList->AddText(ImVec2(textX + textWidth - totalWidth, textY), IM_COL32(150, 150, 160, 255),
                totalLabel.c_str());
        }

        if (showProgress) {
            const float barX = textX;
            const float barWidth = textWidth;
            const float barHeight = 4.0f;
            const float barY = y + height - padding - barHeight;

            drawList->AddRectFilled(ImVec2(barX, barY), ImVec2(barX + barWidth, barY + barHeight),
                IM_COL32(255, 255, 255, 35), barHeight * 0.5f);

            float fraction = 0.0f;
            if (snapshot.duration > 0.0) fraction = static_cast<float>(position / snapshot.duration);
            if (fraction < 0.0f) fraction = 0.0f;
            if (fraction > 1.0f) fraction = 1.0f;

            if (fraction > 0.0f) {
                drawList->AddRectFilled(ImVec2(barX, barY), ImVec2(barX + barWidth * fraction, barY + barHeight),
                    accent, barHeight * 0.5f);
            }
        }

        drawList->AddRect(positionMin, positionMax, border, g_cornerRadius, 0, 1.0f);
    }

    bool IsEnabled() { return g_enabled != 0; }
    void SetEnabled(bool enabled) { InterlockedExchange(&g_enabled, enabled ? 1 : 0); }

    float* GetAccentColor() { return g_accent; }
    void SetAccentColor(const float color[4]) {
        g_accent[0] = color[0];
        g_accent[1] = color[1];
        g_accent[2] = color[2];
        g_accent[3] = color[3];
    }

    float* GetPosition() { return g_position; }
    void SetPosition(const float position[2]) {
        g_position[0] = position[0];
        g_position[1] = position[1];
    }

    float GetBackgroundOpacity() { return g_backgroundOpacity; }
    void SetBackgroundOpacity(float opacity) { g_backgroundOpacity = opacity; }

    float GetCornerRadius() { return g_cornerRadius; }
    void SetCornerRadius(float radius) { g_cornerRadius = radius; }

    bool IsShowProgress() { return g_showProgress != 0; }
    void SetShowProgress(bool enabled) { InterlockedExchange(&g_showProgress, enabled ? 1 : 0); }

    bool IsShowTime() { return g_showTime != 0; }
    void SetShowTime(bool enabled) { InterlockedExchange(&g_showTime, enabled ? 1 : 0); }

    bool IsShowArtist() { return g_showArtist != 0; }
    void SetShowArtist(bool enabled) { InterlockedExchange(&g_showArtist, enabled ? 1 : 0); }
}
