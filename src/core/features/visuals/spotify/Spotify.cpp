#include "pch.h"
#include "Spotify.h"
#include "../../../diagnostics/Log.h"
#include "../../../../render/Renderer.h"
#include "imgui.h"
#include "imgui_internal.h"
#include <atomic>
#include <mutex>
#include <string>
#include <vector>
#include <cstring>
#include <cstdio>

#include <wincodec.h>
#include <shlwapi.h>

#include <winrt/base.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Media.Control.h>
#include <winrt/Windows.Storage.Streams.h>

#pragma comment(lib, "windowsapp.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "shlwapi.lib")

namespace Spotify {

    namespace {

        using namespace std::chrono_literals;
        namespace wf = winrt::Windows::Foundation;
        namespace media = winrt::Windows::Media::Control;
        namespace streams = winrt::Windows::Storage::Streams;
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

        std::mutex g_artMutex;
        std::vector<uint8_t> g_artPixels;
        int g_artWidth = 0;
        int g_artHeight = 0;
        std::atomic<uint32_t> g_artVersion{ 0 };
        std::string g_artKey;

        ID3D11ShaderResourceView* g_artView = nullptr;
        ID3D11Texture2D* g_artTexture = nullptr;
        uint32_t g_artUploadedVersion = 0;
        volatile LONG g_artRelease = 0;
        volatile LONG g_artClosed = 0;
        volatile LONG g_artLog = 0;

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

        double g_clockPos = 0.0;
        int64_t g_clockMs = 0;
        std::string g_clockKey;
        bool g_clockValid = false;
        double g_clockLastReported = 0.0;
        int64_t g_clockLastSampleMs = 0;
        int g_clockPausedSamples = 0;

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

        bool DecodeArtwork(const uint8_t* data, uint32_t size, std::vector<uint8_t>& pixels,
            int& width, int& height) {
            if (!data || size == 0) return false;

            IStream* stream = nullptr;
            IWICImagingFactory* factory = nullptr;
            IWICBitmapDecoder* decoder = nullptr;
            IWICBitmapFrameDecode* frame = nullptr;
            IWICFormatConverter* converter = nullptr;
            IWICBitmapScaler* scaler = nullptr;
            bool decoded = false;

            do {
                stream = SHCreateMemStream(data, size);
                if (!stream) break;

                if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                    IID_PPV_ARGS(&factory)))) break;

                if (FAILED(factory->CreateDecoderFromStream(stream, nullptr,
                    WICDecodeMetadataCacheOnLoad, &decoder))) break;
                if (FAILED(decoder->GetFrame(0, &frame))) break;

                if (FAILED(factory->CreateFormatConverter(&converter))) break;
                if (FAILED(converter->Initialize(frame, GUID_WICPixelFormat32bppRGBA,
                    WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))) break;

                UINT w = 0;
                UINT h = 0;
                converter->GetSize(&w, &h);
                if (w == 0 || h == 0) break;

                IWICBitmapSource* source = converter;
                if (w > 512 || h > 512) {
                    UINT nw = 512;
                    UINT nh = 512;
                    if (w >= h) nh = static_cast<UINT>((static_cast<uint64_t>(h) * 512) / w);
                    else        nw = static_cast<UINT>((static_cast<uint64_t>(w) * 512) / h);
                    if (nw == 0) nw = 1;
                    if (nh == 0) nh = 1;

                    if (SUCCEEDED(factory->CreateBitmapScaler(&scaler))
                        && SUCCEEDED(scaler->Initialize(converter, nw, nh, WICBitmapInterpolationModeFant))) {
                        source = scaler;
                        w = nw;
                        h = nh;
                    }
                }

                if (w == 0 || h == 0 || w > 1024 || h > 1024) break;

                const size_t stride = static_cast<size_t>(w) * 4;
                pixels.resize(stride * h);
                if (FAILED(source->CopyPixels(nullptr, static_cast<UINT>(stride),
                    static_cast<UINT>(pixels.size()), pixels.data()))) {
                    pixels.clear();
                    break;
                }

                width = static_cast<int>(w);
                height = static_cast<int>(h);
                decoded = true;
            } while (false);

            if (scaler) scaler->Release();
            if (converter) converter->Release();
            if (frame) frame->Release();
            if (decoder) decoder->Release();
            if (factory) factory->Release();
            if (stream) stream->Release();
            return decoded;
        }

        void FetchArtwork(const media::GlobalSystemMediaTransportControlsSessionMediaProperties& properties) {
            std::vector<uint8_t> pixels;
            int width = 0;
            int height = 0;
            bool decoded = false;

            try {
                const auto thumbnail = properties.Thumbnail();
                if (thumbnail) {
                    const auto openOperation = thumbnail.OpenReadAsync();
                    if (WaitForAsync(openOperation, 4000)) {
                        const auto stream = openOperation.GetResults();
                        const uint64_t size = stream ? stream.Size() : 0;
                        if (size > 0 && size <= 8ull * 1024ull * 1024ull) {
                            streams::DataReader reader(stream);
                            const auto loadOperation = reader.LoadAsync(static_cast<uint32_t>(size));
                            if (WaitForAsync(loadOperation, 4000)) {
                                std::vector<uint8_t> bytes(static_cast<size_t>(size));
                                reader.ReadBytes(winrt::array_view<uint8_t>(
                                    bytes.data(), static_cast<uint32_t>(bytes.size())));
                                decoded = DecodeArtwork(bytes.data(), static_cast<uint32_t>(bytes.size()),
                                    pixels, width, height);
                            }
                        }
                    }
                }
            }
            catch (...) {
                decoded = false;
            }

            {
                std::lock_guard<std::mutex> lock(g_artMutex);
                g_artPixels = std::move(pixels);
                g_artWidth = width;
                g_artHeight = height;
            }
            g_artVersion.fetch_add(1);

            if (decoded && InterlockedExchange(&g_artLog, 1) == 0) {
                Log("[Lavender] Spotify: artwork ready (%dx%d)\n", width, height);
            }
        }

        void ReleaseArtwork() {
            if (g_artView) { g_artView->Release(); g_artView = nullptr; }
            if (g_artTexture) { g_artTexture->Release(); g_artTexture = nullptr; }
        }

        void UploadArtwork() {
            if (g_artClosed != 0) return;
            if (g_artVersion.load() == g_artUploadedVersion) return;

            std::vector<uint8_t> pixels;
            int width = 0;
            int height = 0;
            {
                std::lock_guard<std::mutex> lock(g_artMutex);
                pixels = g_artPixels;
                width = g_artWidth;
                height = g_artHeight;
            }

            g_artUploadedVersion = g_artVersion.load();
            ReleaseArtwork();

            ID3D11Device* device = Renderer::GetDevice();
            if (!device || pixels.empty() || width <= 0 || height <= 0) return;

            D3D11_TEXTURE2D_DESC textureDesc = {};
            textureDesc.Width = static_cast<UINT>(width);
            textureDesc.Height = static_cast<UINT>(height);
            textureDesc.MipLevels = 1;
            textureDesc.ArraySize = 1;
            textureDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
            textureDesc.SampleDesc.Count = 1;
            textureDesc.Usage = D3D11_USAGE_IMMUTABLE;
            textureDesc.BindFlags = D3D11_BIND_SHADER_RESOURCE;

            const D3D11_SUBRESOURCE_DATA initial = {
                pixels.data(), static_cast<UINT>(width) * 4u, 0
            };

            if (FAILED(device->CreateTexture2D(&textureDesc, &initial, &g_artTexture))) {
                g_artTexture = nullptr;
                return;
            }

            D3D11_SHADER_RESOURCE_VIEW_DESC viewDesc = {};
            viewDesc.Format = textureDesc.Format;
            viewDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
            viewDesc.Texture2D.MipLevels = 1;

            if (FAILED(device->CreateShaderResourceView(g_artTexture, &viewDesc, &g_artView))) {
                ReleaseArtwork();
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

                            if (snapshot.hasTrack) {
                                const std::string artKey = std::string(snapshot.title)
                                    + "\x1f" + snapshot.artist;
                                if (artKey != g_artKey) {
                                    g_artKey = artKey;
                                    FetchArtwork(properties);
                                }
                            }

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
                        LogFile("[Lavender] Spotify: no active media session\n");
                    }
                    else if (state == "no-properties") {
                        LogFile("[Lavender] Spotify: media properties unavailable\n");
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
        g_artKey.clear();
        g_clockValid = false;
        InterlockedExchange(&g_artClosed, 1);
        InterlockedExchange(&g_artRelease, 1);
    }

    void Render() {
        if (InterlockedExchange(&g_artRelease, 0) != 0) {
            g_artUploadedVersion = 0;
            ReleaseArtwork();
        }

        if (g_enabled == 0) return;

        ImDrawList* drawList = ImGui::GetBackgroundDrawList();
        if (!drawList) return;

        Snapshot snapshot;
        {
            std::lock_guard<std::mutex> lock(g_snapshotMutex);
            snapshot = g_snapshot;
        }
        if (!snapshot.hasTrack) {
            g_clockValid = false;
            if (InterlockedExchange(&g_renderWaitLog, 1) == 0) {
                Log("[Lavender] Spotify: card enabled, waiting for track data\n");
            }
            return;
        }

        UploadArtwork();

        const int64_t nowMs = NowMs();
        const std::string clockKey = std::string(snapshot.title) + "\x1f" + snapshot.artist;

        if (!g_clockValid || clockKey != g_clockKey) {
            g_clockPos = snapshot.position;
            g_clockMs = nowMs;
            g_clockKey = clockKey;
            g_clockValid = true;
            g_clockLastReported = snapshot.position;
            g_clockLastSampleMs = snapshot.updatedMs;
            g_clockPausedSamples = snapshot.playing ? 0 : 1;
        }
        else {
            if (snapshot.playing) {
                g_clockPausedSamples = 0;
            }
            else if (g_clockPausedSamples < 8) {
                g_clockPausedSamples++;
            }

            const bool advancing = (g_clockPausedSamples <= 2);

            if (advancing) {
                const double frameSec = static_cast<double>(nowMs - g_clockMs) / 1000.0;
                if (frameSec > 0.0 && frameSec < 2.0) g_clockPos += frameSec;
            }
            g_clockMs = nowMs;

            if (snapshot.updatedMs != g_clockLastSampleMs) {
                g_clockLastSampleMs = snapshot.updatedMs;

                const double delta = snapshot.position - g_clockLastReported;
                if (delta < -1.5) {
                    g_clockPos = snapshot.position;
                }
                else if (delta > 0.25) {
                    g_clockPausedSamples = 0;
                }
                g_clockLastReported = snapshot.position;
            }

            const double error = snapshot.position - g_clockPos;
            if (error > 1.5) {
                g_clockPos = snapshot.position;
            }
            else if (error > 0.0) {
                g_clockPos += error * 0.08;
            }
        }

        double position = g_clockPos;
        if (snapshot.duration > 0.0 && position > snapshot.duration) position = snapshot.duration;
        if (position < 0.0) position = 0.0;

        const bool showArtist = g_showArtist != 0;
        const bool showProgress = g_showProgress != 0;
        const bool showTime = g_showTime != 0;

        const ImGuiIO& io = ImGui::GetIO();
        const float padding = 10.0f;
        const float accentWidth = 3.0f;
        const float artworkSize = 56.0f;
        const float artworkGap = 11.0f;
        const float width = 296.0f;

        const float titleHeight = ImGui::GetTextLineHeight();
        const float subHeight = ImGui::GetTextLineHeight() * 0.92f;

        float textHeight = padding + titleHeight + 3.0f;
        if (showArtist) textHeight += subHeight + 2.0f;
        if (showProgress) textHeight += 7.0f;
        if (showTime) textHeight += subHeight + 3.0f;
        textHeight += padding - 2.0f;

        const float artworkHeight = artworkSize + padding * 2.0f;
        const float height = textHeight > artworkHeight ? textHeight : artworkHeight;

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

        const float artworkX = x + padding + accentWidth + 3.0f;
        const float artworkY = y + (height - artworkSize) * 0.5f;
        const ImVec2 artworkMin(artworkX, artworkY);
        const ImVec2 artworkMax(artworkX + artworkSize, artworkY + artworkSize);

        if (g_artView) {
            drawList->AddImageRounded((ImTextureID)(intptr_t)g_artView, artworkMin, artworkMax,
                ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f), IM_COL32_WHITE, 4.0f);
        }
        else {
            drawList->AddRectFilled(artworkMin, artworkMax, IM_COL32(255, 255, 255, 16), 4.0f);
            drawList->AddRect(artworkMin, artworkMax, IM_COL32(255, 255, 255, 30), 4.0f);
        }

        const float textX = artworkX + artworkSize + artworkGap;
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
