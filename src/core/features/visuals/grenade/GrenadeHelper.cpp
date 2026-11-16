#include "pch.h"
#include "GrenadeHelper.h"
#include "GrenadeSpotsBuiltin.h"
#include "core/config/ConfigManager.h"
#include "core/features/combat/CombatShared.h"
#include "config/OffsetConfig.h"
#include "render/Renderer.h"
#include "render/Style.h"
#include "render/Widgets.h"
#include "imgui.h"
#include <cctype>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>

namespace GrenadeHelper {

    namespace {

        constexpr int kMaxMapName = 64;

        struct AimPoint {
            std::string label;
            Type        type = Type::Smoke;
            float       pitch = 0.0f;
            float       yaw = 0.0f;
            std::string throwType;
        };

        struct Spot {
            float                x = 0.0f, y = 0.0f, z = 0.0f;
            bool                 builtin = false;
            std::vector<AimPoint> aims;
        };

        struct MapSpots {
            std::string      map;
            std::vector<Spot> spots;
        };

        static std::vector<MapSpots> g_maps;

        static std::string              g_userDir;
        static std::vector<std::string> g_loadedFiles;

        static bool      g_enabled = false;
        static bool      g_visible = true;
        static float     g_circleRadius = 28.0f;
        static float     g_circleThickness = 2.0f;
        static float     g_textSize = 13.0f;
        static int       g_addKey = VK_F4;
        static int       g_deleteKey = VK_F6;

        static bool g_filter[4] = { true, true, true, true };

        static float g_circleColor[4] = { 0.30f, 0.55f, 1.00f, 0.75f };
        static float g_activeColor[4] = { 0.20f, 1.00f, 0.45f, 0.95f };
        static float g_lineColor[4] = { 1.00f, 1.00f, 1.00f, 0.65f };
        static float g_helpTextColor[4] = { 1.00f, 1.00f, 1.00f, 0.95f };

        static char      g_currentMap[kMaxMapName] = {};
        static ULONGLONG g_lastMapCheck = 0;

        static bool  g_addOpen = false;
        static char  g_popupLabel[128] = {};
        static char  g_popupThrow[64] = {};
        static int   g_popupType = 0;
        static char  g_importBuf[512] = {};
        static float g_pendingX = 0.0f, g_pendingY = 0.0f, g_pendingZ = 0.0f;
        static float g_pendingPitch = 0.0f, g_pendingYaw = 0.0f;

        static bool g_deleteOpen = false;
        static int  g_deleteMap = -1;
        static int  g_deleteSpot = -1;

        static bool g_addDown = false;
        static bool g_deleteDown = false;

        static float g_vm[16] = {};
        static float g_screenW = 0.0f;
        static float g_screenH = 0.0f;


        static float SafeReadF32(uintptr_t addr) {
            __try { return *reinterpret_cast<float*>(addr); }
            __except (EXCEPTION_EXECUTE_HANDLER) { return 0.0f; }
        }

        static uint8_t SafeReadU8(uintptr_t addr) {
            __try { return *reinterpret_cast<uint8_t*>(addr); }
            __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
        }

        static uintptr_t SafeReadPtr(uintptr_t addr) {
            __try { return *reinterpret_cast<uintptr_t*>(addr); }
            __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
        }

        static Vec3 SafeReadVec3(uintptr_t addr) {
            Vec3 v{};
            __try {
                v.x = *reinterpret_cast<float*>(addr + 0);
                v.y = *reinterpret_cast<float*>(addr + 4);
                v.z = *reinterpret_cast<float*>(addr + 8);
            }
            __except (EXCEPTION_EXECUTE_HANDLER) {}
            return v;
        }

        static bool ReadCString(uintptr_t addr, char* out, int capacity) {
            out[0] = '\0';
            if (addr < 0x10000 || capacity <= 1) return false;

            __try {
                for (int i = 0; i < capacity - 1; ++i) {
                    const char c = *reinterpret_cast<const char*>(addr + i);
                    out[i] = c;
                    if (c == '\0') return out[0] != '\0';
                }
            }
            __except (EXCEPTION_EXECUTE_HANDLER) {
                out[0] = '\0';
                return false;
            }

            out[capacity - 1] = '\0';
            return out[0] != '\0';
        }

        static bool GetLocalOrigin(Vec3& out) {
            const uintptr_t pawn = CombatShared::GetLocalPawn();
            if (!pawn) return false;
            if (!OffsetConfig::fields.m_pGameSceneNode || !OffsetConfig::fields.m_vecAbsOrigin) return false;

            const uintptr_t sceneNode = SafeReadPtr(pawn + OffsetConfig::fields.m_pGameSceneNode);
            if (sceneNode < 0x10000) return false;

            out = SafeReadVec3(sceneNode + OffsetConfig::fields.m_vecAbsOrigin);
            return out.x != 0.0f || out.y != 0.0f || out.z != 0.0f;
        }

        static Vec3 ViewAngles() {
            return OffsetConfig::globals.dwViewAngles
                ? SafeReadVec3(OffsetConfig::globals.dwViewAngles)
                : Vec3{};
        }

        static bool GameFocused() {
            HWND fg = GetForegroundWindow();
            if (!fg) return false;
            DWORD pid = 0;
            GetWindowThreadProcessId(fg, &pid);
            return pid == GetCurrentProcessId();
        }

        static bool KeyDown(int key) {
            return key != 0 && (GetAsyncKeyState(key) & 0x8000) != 0;
        }


        static std::string NormalizeMapName(const char* raw) {
            if (!raw || !raw[0]) return {};

            std::string s = raw;

            const size_t slash = s.find_last_of("/\\");
            if (slash != std::string::npos) s = s.substr(slash + 1);

            const size_t dot = s.find('.');
            if (dot != std::string::npos) s = s.substr(0, dot);

            for (char& c : s) c = (char)std::tolower((unsigned char)c);

            if (s.size() < 3 || s.size() >= 48) return {};

            bool underscore = false;
            for (char c : s) {
                if (c == '_') {
                    underscore = true;
                }
                else if (!std::isalnum((unsigned char)c)) {
                    return {};
                }
            }

            if (!underscore) return {};
            return s;
        }

        static bool LooksLikeMapPrefix(uintptr_t addr) {
            const char a = (char)SafeReadU8(addr);
            const char b = (char)SafeReadU8(addr + 1);
            const char c = (char)SafeReadU8(addr + 2);
            if (c != '_') return false;

            const int pair = (std::tolower((unsigned char)a) << 8) | std::tolower((unsigned char)b);
            switch (pair) {
            case ('d' << 8) | 'e':
            case ('c' << 8) | 's':
            case ('a' << 8) | 'r':
            case ('a' << 8) | 'i':
            case ('a' << 8) | 'w':
            case ('s' << 8) | 'u':
            case ('b' << 8) | 'h':
            case ('m' << 8) | 'g':
            case ('g' << 8) | 'g':
            case ('f' << 8) | 'y':
                return true;
            default:
                return false;
            }
        }

        static std::string DetectMapName() {
            const uintptr_t globalVars = OffsetConfig::globals.dwGlobalVars
                ? SafeReadPtr(OffsetConfig::globals.dwGlobalVars)
                : 0;

            char buffer[96] = {};

            if (globalVars > 0x10000) {
                const uint32_t pointerOffsets[] = { 0x188, 0x180 };
                for (uint32_t offset : pointerOffsets) {
                    const uintptr_t stringPtr = SafeReadPtr(globalVars + offset);
                    if (!ReadCString(stringPtr, buffer, sizeof(buffer))) continue;

                    const std::string name = NormalizeMapName(buffer);
                    if (!name.empty()) return name;
                }

                for (uint32_t i = 0; i + 4 < 0x400; ++i) {
                    if (!LooksLikeMapPrefix(globalVars + i)) continue;

                    if (!ReadCString(globalVars + i, buffer, sizeof(buffer))) continue;
                    const std::string name = NormalizeMapName(buffer);
                    if (!name.empty()) return name;
                }
            }

            return {};
        }

        static void RefreshMapName() {
            const ULONGLONG now = GetTickCount64();
            if ((now - g_lastMapCheck) < 1500) return;
            g_lastMapCheck = now;

            const std::string name = DetectMapName();
            strncpy_s(g_currentMap, name.c_str(), sizeof(g_currentMap) - 1);
        }

        static MapSpots* CurrentMap() {
            if (!g_currentMap[0]) return nullptr;
            for (MapSpots& map : g_maps) {
                if (map.map == g_currentMap) return &map;
            }
            return nullptr;
        }

        static MapSpots& GetOrCreateMap(const std::string& name) {
            for (MapSpots& map : g_maps) {
                if (map.map == name) return map;
            }
            g_maps.push_back({ name, {} });
            return g_maps.back();
        }


        static std::string Sanitize(const std::string& text) {
            std::string out = text;
            for (char& c : out) {
                if (c == '\t' || c == '\r' || c == '\n') c = ' ';
            }
            return out;
        }

        static std::vector<std::string> SplitTabs(const std::string& line) {
            std::vector<std::string> out;
            size_t start = 0;
            while (true) {
                const size_t tab = line.find('\t', start);
                if (tab == std::string::npos) {
                    out.push_back(line.substr(start));
                    break;
                }
                out.push_back(line.substr(start, tab - start));
                start = tab + 1;
            }
            return out;
        }

        static Type ParseType(const std::string& text) {
            if (text == "molotov" || text == "fire") return Type::Molotov;
            if (text == "frag" || text == "he") return Type::Frag;
            if (text == "flash") return Type::Flash;
            return Type::Smoke;
        }

        static const char* TypeKey(Type type) {
            switch (type) {
            case Type::Molotov: return "molotov";
            case Type::Frag:    return "frag";
            case Type::Flash:   return "flash";
            default:            return "smoke";
            }
        }

        static void LoadBuiltins() {
            using namespace GrenadeHelperBuiltin;

            for (int m = 0; m < kMapCount; ++m) {
                const BuiltinMap& builtinMap = kMaps[m];
                MapSpots& map = GetOrCreateMap(builtinMap.name);

                for (int s = 0; s < builtinMap.spotCount; ++s) {
                    const BuiltinSpot& builtinSpot = kSpots[builtinMap.spotFirst + s];

                    Spot spot;
                    spot.x = builtinSpot.x;
                    spot.y = builtinSpot.y;
                    spot.z = builtinSpot.z;
                    spot.builtin = true;

                    for (int a = 0; a < builtinSpot.aimCount; ++a) {
                        const BuiltinAim& builtinAim = kAims[builtinSpot.aimFirst + a];

                        AimPoint aim;
                        aim.label = builtinAim.label;
                        aim.type = ParseType(builtinAim.type);
                        aim.pitch = builtinAim.pitch;
                        aim.yaw = builtinAim.yaw;
                        aim.throwType = builtinAim.throwType;
                        spot.aims.push_back(aim);
                    }

                    map.spots.push_back(spot);
                }
            }
        }

        static bool ParseUserFile(const std::filesystem::path& path) {
            std::ifstream file(path);
            if (!file.is_open()) return false;

            MapSpots* map = nullptr;
            Spot* spot = nullptr;

            std::string line;
            while (std::getline(file, line)) {
                if (line.empty() || line[0] == '#') continue;

                const std::vector<std::string> parts = SplitTabs(line);
                if (parts.empty()) continue;

                if (parts[0] == "map" && parts.size() >= 2) {
                    const std::string name = NormalizeMapName(parts[1].c_str());
                    map = name.empty() ? nullptr : &GetOrCreateMap(name);
                    spot = nullptr;
                }
                else if (parts[0] == "spot" && map && parts.size() >= 4) {
                    Spot entry;
                    entry.x = (float)atof(parts[1].c_str());
                    entry.y = (float)atof(parts[2].c_str());
                    entry.z = (float)atof(parts[3].c_str());
                    entry.builtin = false;
                    map->spots.push_back(entry);
                    spot = &map->spots.back();
                }
                else if (parts[0] == "aim" && spot && parts.size() >= 6) {
                    AimPoint aim;
                    aim.label = parts[1];
                    aim.type = ParseType(parts[2]);
                    aim.pitch = (float)atof(parts[3].c_str());
                    aim.yaw = (float)atof(parts[4].c_str());
                    aim.throwType = parts[5];
                    spot->aims.push_back(aim);
                }
            }

            return true;
        }

        static void Save();

        static void Load() {
            g_maps.clear();
            g_loadedFiles.clear();

            LoadBuiltins();

            if (g_userDir.empty()) return;

            std::error_code ec;
            if (!std::filesystem::exists(g_userDir, ec)) return;

            for (const auto& entry : std::filesystem::directory_iterator(g_userDir, ec)) {
                if (ec) break;
                if (!entry.is_regular_file(ec)) continue;
                if (entry.path().extension() != ".txt") continue;

                if (ParseUserFile(entry.path())) {
                    g_loadedFiles.push_back(entry.path().filename().string());
                }
            }
        }

        static void MigrateLegacyFile() {
            if (!g_loadedFiles.empty()) return;

            const std::filesystem::path legacy =
                std::filesystem::path(ConfigManager::GetDirectory()) / "grenades.txt";

            std::error_code ec;
            if (!std::filesystem::exists(legacy, ec)) return;
            if (!ParseUserFile(legacy)) return;

            Save();

            std::error_code renameError;
            std::filesystem::rename(legacy, std::filesystem::path(legacy.string() + ".migrated"), renameError);
        }

        static bool Contains(const std::vector<std::string>& list, const std::string& value) {
            return std::find(list.begin(), list.end(), value) != list.end();
        }

        static void Save() {
            if (g_userDir.empty()) return;

            std::error_code ec;
            std::filesystem::create_directories(g_userDir, ec);

            std::vector<std::string> written;

            for (const MapSpots& map : g_maps) {
                std::vector<const Spot*> userSpots;
                for (const Spot& spot : map.spots) {
                    if (!spot.builtin) userSpots.push_back(&spot);
                }
                if (userSpots.empty()) continue;

                const std::string fileName = Sanitize(map.map) + ".txt";
                const std::filesystem::path path = std::filesystem::path(g_userDir) / fileName;

                std::ofstream file(path, std::ios::trunc);
                if (!file.is_open()) continue;

                written.push_back(fileName);

                file << "# lavender grenade helper - user spots for " << map.map << "\n";
                file << "# map <TAB> name / spot <TAB> x <TAB> y <TAB> z / aim <TAB> label <TAB> type <TAB> pitch <TAB> yaw <TAB> throw\n";
                file << "map\t" << map.map << "\n";

                for (const Spot* spot : userSpots) {
                    file << "spot\t" << spot->x << "\t" << spot->y << "\t" << spot->z << "\n";

                    for (const AimPoint& aim : spot->aims) {
                        file << "aim\t"
                            << Sanitize(aim.label) << "\t"
                            << TypeKey(aim.type) << "\t"
                            << aim.pitch << "\t"
                            << aim.yaw << "\t"
                            << Sanitize(aim.throwType) << "\n";
                    }
                }
            }

            for (const std::string& previous : g_loadedFiles) {
                if (Contains(written, previous)) continue;

                std::error_code removeError;
                std::filesystem::remove(std::filesystem::path(g_userDir) / previous, removeError);
            }

            g_loadedFiles = written;
        }


        static const char* TypeName(Type type) {
            switch (type) {
            case Type::Molotov: return "Molotov";
            case Type::Frag:    return "Frag";
            case Type::Flash:   return "Flash";
            default:            return "Smoke";
            }
        }

        static ImU32 TypeColor(Type type) {
            switch (type) {
            case Type::Molotov: return IM_COL32(255, 120, 30, 255);
            case Type::Frag:    return IM_COL32(80, 220, 80, 255);
            case Type::Flash:   return IM_COL32(255, 255, 100, 255);
            default:            return IM_COL32(180, 180, 180, 255);
            }
        }

        static bool AimPassesFilter(const AimPoint& aim) {
            const int index = (int)aim.type;
            return index >= 0 && index < 4 && g_filter[index];
        }

        static bool SpotPassesFilter(const Spot& spot) {
            for (const AimPoint& aim : spot.aims) {
                if (AimPassesFilter(aim)) return true;
            }
            return false;
        }

        static bool PlayerInSpot(const Spot& spot, const Vec3& origin) {
            const float dx = origin.x - spot.x;
            const float dy = origin.y - spot.y;
            const float dz = origin.z - spot.z;
            return (dx * dx + dy * dy) <= g_circleRadius * g_circleRadius
                && fabsf(dz) < 128.0f;
        }

        static void FindActiveSpot(const Vec3& origin, int& mapIndex, int& spotIndex) {
            mapIndex = -1;
            spotIndex = -1;

            for (int m = 0; m < (int)g_maps.size(); ++m) {
                if (g_maps[m].map != g_currentMap) continue;

                for (int s = 0; s < (int)g_maps[m].spots.size(); ++s) {
                    if (g_maps[m].spots[s].builtin) continue;

                    if (PlayerInSpot(g_maps[m].spots[s], origin)) {
                        mapIndex = m;
                        spotIndex = s;
                        return;
                    }
                }
            }
        }

        static void CaptureSpot() {
            Vec3 origin{};
            if (!GetLocalOrigin(origin)) return;

            const Vec3 angles = ViewAngles();

            g_pendingX = origin.x;
            g_pendingY = origin.y;
            g_pendingZ = origin.z;
            g_pendingPitch = angles.x;
            g_pendingYaw = angles.y;

            memset(g_popupLabel, 0, sizeof(g_popupLabel));
            memset(g_popupThrow, 0, sizeof(g_popupThrow));
            memset(g_importBuf, 0, sizeof(g_importBuf));
            g_popupType = 0;
            g_addOpen = true;
        }


        static bool CaptureFrame() {
            if (!OffsetConfig::globals.dwViewMatrix) return false;

            __try {
                memcpy(g_vm, reinterpret_cast<const void*>(OffsetConfig::globals.dwViewMatrix), sizeof(g_vm));
            }
            __except (EXCEPTION_EXECUTE_HANDLER) {
                return false;
            }

            const ImVec2 display = ImGui::GetIO().DisplaySize;
            g_screenW = display.x;
            g_screenH = display.y;
            return g_screenW > 0.0f && g_screenH > 0.0f;
        }

        static bool Project(const Vec3& world, ImVec2& out) {
            const float w = g_vm[12] * world.x + g_vm[13] * world.y + g_vm[14] * world.z + g_vm[15];
            if (w < 0.001f) return false;

            const float inv = 1.0f / w;
            const float x = g_vm[0] * world.x + g_vm[1] * world.y + g_vm[2] * world.z + g_vm[3];
            const float y = g_vm[4] * world.x + g_vm[5] * world.y + g_vm[6] * world.z + g_vm[7];

            out.x = g_screenW * 0.5f + x * inv * g_screenW * 0.5f;
            out.y = g_screenH * 0.5f - y * inv * g_screenH * 0.5f;
            return true;
        }

        static ImU32 ColU32(const float color[4], float alphaScale = 1.0f) {
            int a = (int)(color[3] * 255.0f * alphaScale);
            if (a < 0) a = 0;
            if (a > 255) a = 255;
            return IM_COL32((int)(color[0] * 255.0f), (int)(color[1] * 255.0f),
                (int)(color[2] * 255.0f), a);
        }

        static ImU32 ApplyOpacity(ImU32 color, float scale) {
            const int a = (int)((float)((color >> 24) & 0xFF) * scale);
            return (color & 0x00FFFFFF) | ((ImU32)std::clamp(a, 0, 255) << 24);
        }


        static void DrawGroundCircle(ImDrawList* drawList, const Spot& spot, bool active,
            ImFont* font, float fontSize) {
            constexpr int kSegments = 32;
            constexpr float kLabelHeight = 30.0f;

            std::vector<const AimPoint*> visible;
            for (const AimPoint& aim : spot.aims) {
                if (AimPassesFilter(aim)) visible.push_back(&aim);
            }
            if (visible.empty()) return;

            const ImU32 color = active ? ColU32(g_activeColor) : ColU32(g_circleColor);
            const ImU32 textColor = ColU32(g_helpTextColor);

            ImVec2 groundScreen{};
            if (!Project(Vec3{ spot.x, spot.y, spot.z }, groundScreen)) return;

            ImVec2 labelScreen{};
            const bool labelVisible = Project(Vec3{ spot.x, spot.y, spot.z + kLabelHeight }, labelScreen);

            ImVec2 points[kSegments];
            int count = 0;
            for (int i = 0; i < kSegments; ++i) {
                const float angle = (float)i / (float)kSegments * 2.0f * 3.14159265358979323846f;
                ImVec2 screen{};
                if (!Project(Vec3{
                        spot.x + cosf(angle) * g_circleRadius,
                        spot.y + sinf(angle) * g_circleRadius,
                        spot.z }, screen)) {
                    continue;
                }
                points[count++] = screen;
            }

            if (count == 0) return;

            for (int i = 0; i < count; ++i) {
                drawList->AddLine(points[i], points[(i + 1) % count], color, g_circleThickness);
            }

            if (!active && labelVisible) {
                drawList->AddLine(groundScreen, labelScreen, ApplyOpacity(color, 0.6f), 1.0f);

                float ty = labelScreen.y - 4.0f;
                for (int i = (int)visible.size() - 1; i >= 0; --i) {
                    const AimPoint* aim = visible[i];
                    const ImVec2 size = font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, aim->label.c_str());
                    ty -= size.y + 1.0f;
                    const float tx = labelScreen.x - size.x * 0.5f;

                    drawList->AddText(font, fontSize, ImVec2(tx + 1.0f, ty + 1.0f),
                        IM_COL32(0, 0, 0, 160), aim->label.c_str());
                    drawList->AddText(font, fontSize, ImVec2(tx, ty),
                        active ? color : TypeColor(aim->type), aim->label.c_str());
                }
            }
        }

        static void DrawAimPoint(ImDrawList* drawList, const AimPoint& aim,
            const Vec3& camera, ImFont* font, float fontSize) {
            const float pitchRad = aim.pitch * (3.14159265358979323846f / 180.0f);
            const float yawRad = aim.yaw * (3.14159265358979323846f / 180.0f);

            const float cosPitch = cosf(pitchRad);
            const Vec3 direction{
                cosPitch * cosf(yawRad),
                cosPitch * sinf(yawRad),
                -sinf(pitchRad)
            };

            const Vec3 aimWorld = camera + direction * 8000.0f;

            ImVec2 aimScreen{};
            if (!Project(aimWorld, aimScreen)) return;

            constexpr float kMargin = 16.0f;
            aimScreen.x = std::clamp(aimScreen.x, kMargin, g_screenW - kMargin);
            aimScreen.y = std::clamp(aimScreen.y, kMargin, g_screenH - kMargin);

            const ImVec2 center{ g_screenW * 0.5f, g_screenH * 0.5f };
            const ImU32 lineColor = ColU32(g_lineColor);
            const ImU32 dotColor = TypeColor(aim.type);
            const ImU32 textColor = ColU32(g_helpTextColor);

            drawList->AddLine(center, aimScreen, ApplyOpacity(lineColor, 0.8f), 1.0f);

            drawList->AddCircleFilled(aimScreen, 3.0f, dotColor, 16);
            drawList->AddCircle(aimScreen, 3.0f, IM_COL32(0, 0, 0, 200), 16, 1.2f);

            const float side = (aimScreen.x < g_screenW * 0.5f) ? -1.0f : 1.0f;
            const float vert = (aimScreen.y < g_screenH * 0.5f) ? 1.0f : -1.0f;

            constexpr float kSeg1 = 20.0f;
            constexpr float kSeg2 = 60.0f;
            constexpr float kC45 = 0.70710678f;

            const ImVec2 p1{
                aimScreen.x + side * kC45 * kSeg1,
                aimScreen.y - vert * kC45 * kSeg1
            };
            const ImVec2 p2{ p1.x + side * kSeg2, p1.y };

            drawList->AddLine(aimScreen, p1, ApplyOpacity(lineColor, 0.9f), 1.3f);
            drawList->AddLine(p1, p2, ApplyOpacity(lineColor, 0.9f), 1.3f);

            const char* labelText = aim.label.c_str();
            const char* throwText = aim.throwType.empty() ? nullptr : aim.throwType.c_str();

            const ImVec2 labelSize = font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, labelText);
            const ImVec2 throwSize = throwText
                ? font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, throwText)
                : ImVec2{ 0.0f, 0.0f };

            constexpr float kLineGap = 2.0f;
            const float totalHeight = labelSize.y + (throwText ? throwSize.y + kLineGap : 0.0f);
            const float maxWidth = (throwSize.x > labelSize.x) ? throwSize.x : labelSize.x;

            float tx = (side > 0.0f) ? p2.x + 4.0f : p2.x - 4.0f - maxWidth;
            float ty = p2.y - totalHeight * 0.5f;

            tx = std::clamp(tx, 2.0f, g_screenW - maxWidth - 2.0f);
            ty = std::clamp(ty, 2.0f, g_screenH - totalHeight - 2.0f);

            drawList->AddText(font, fontSize, ImVec2(tx + 1.0f, ty + 1.0f),
                IM_COL32(0, 0, 0, 180), labelText);
            drawList->AddText(font, fontSize, ImVec2(tx, ty), textColor, labelText);

            if (throwText) {
                const float ty2 = ty + labelSize.y + kLineGap;
                const ImU32 dimColor = ApplyOpacity(textColor, 0.72f);
                drawList->AddText(font, fontSize, ImVec2(tx + 1.0f, ty2 + 1.0f),
                    IM_COL32(0, 0, 0, 180), throwText);
                drawList->AddText(font, fontSize, ImVec2(tx, ty2), dimColor, throwText);
            }
        }


        static void ParseSetposSetang(const char* buffer,
            float& x, float& y, float& z, float& pitch, float& yaw) {
            char text[512];
            strncpy_s(text, buffer, sizeof(text) - 1);
            text[sizeof(text) - 1] = '\0';

            for (char* p = text; *p; ++p) {
                if (*p == ';') *p = '\n';
            }

            const char* p = text;
            while (*p) {
                while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') ++p;

                if (strncmp(p, "setpos", 6) == 0) {
                    p += 6;
                    float a = 0.0f, b = 0.0f, c = 0.0f;
                    if (sscanf_s(p, " %f %f %f", &a, &b, &c) == 3) {
                        x = a;
                        y = b;
                        z = c - 64.0f;
                    }
                }
                else if (strncmp(p, "setang", 6) == 0) {
                    p += 6;
                    float a = 0.0f, b = 0.0f;
                    if (sscanf_s(p, " %f %f", &a, &b) == 2) {
                        pitch = a;
                        yaw = b;
                    }
                }

                while (*p && *p != '\n') ++p;
            }
        }

        static void DrawAddPopup() {
            if (!g_addOpen) return;

            if (!ImGui::IsPopupOpen("Add Grenade Spot##nade")) {
                ImGui::OpenPopup("Add Grenade Spot##nade");
            }

            const ImVec2 center = ImGui::GetMainViewport()->GetCenter();
            ImGui::SetNextWindowPos(center, ImGuiCond_Always, ImVec2(0.5f, 0.5f));
            ImGui::SetNextWindowSize(ImVec2(440.0f, 0.0f), ImGuiCond_Always);

            if (!ImGui::BeginPopupModal("Add Grenade Spot##nade", nullptr,
                    ImGuiWindowFlags_AlwaysAutoResize)) {
                return;
            }

            ImGui::Text("Map: %s", g_currentMap[0] ? g_currentMap : "(unknown)");
            ImGui::Text("Position: %.2f  %.2f  %.2f", g_pendingX, g_pendingY, g_pendingZ);
            ImGui::Text("Angles:   pitch %.2f  yaw %.2f", g_pendingPitch, g_pendingYaw);
            ImGui::Separator();

            ImGui::TextUnformatted("Import from setpos/setang:");
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip(
                    "Coordinates can be copied from csnades.gg.\n\n"
                    "  setpos X Y Z;setang PITCH YAW ROLL\n"
                    "  setpos X Y Z;\n"
                    "  setang PITCH YAW ROLL");
            }

            ImGui::SetNextItemWidth(-70.0f);
            ImGui::InputTextMultiline("##import", g_importBuf, sizeof(g_importBuf), ImVec2(-70.0f, 52.0f));
            ImGui::SameLine();
            if (ImGui::Button("Parse\n##imp", ImVec2(62.0f, 52.0f))) {
                ParseSetposSetang(g_importBuf, g_pendingX, g_pendingY, g_pendingZ,
                    g_pendingPitch, g_pendingYaw);
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("Fill position and angles from pasted setpos/setang.");
            }

            ImGui::Separator();

            ImGui::TextUnformatted("Aim point label:");
            ImGui::SetNextItemWidth(-1.0f);
            ImGui::InputText("##aplabel", g_popupLabel, sizeof(g_popupLabel));

            ImGui::TextUnformatted("Grenade type:");
            ImGui::RadioButton("Smoke##apt", &g_popupType, 0); ImGui::SameLine();
            ImGui::RadioButton("Molotov##apt", &g_popupType, 1); ImGui::SameLine();
            ImGui::RadioButton("Frag##apt", &g_popupType, 2); ImGui::SameLine();
            ImGui::RadioButton("Flash##apt", &g_popupType, 3);

            ImGui::TextUnformatted("Throw type:");
            ImGui::SetNextItemWidth(-1.0f);
            ImGui::InputText("##throwtype", g_popupThrow, sizeof(g_popupThrow));
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("e.g.  Jump throw,  D+Jump throw,  Left click");
            }

            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();

            const std::string targetMap = g_currentMap;
            const bool canSave = !targetMap.empty() && g_popupLabel[0] != '\0';
            if (!canSave) ImGui::BeginDisabled();

            if (ImGui::Button("Save##nadesave", ImVec2(120.0f, 0.0f)) && canSave) {
                AimPoint aim;
                aim.label = g_popupLabel;
                aim.type = (Type)g_popupType;
                aim.pitch = g_pendingPitch;
                aim.yaw = g_pendingYaw;
                aim.throwType = g_popupThrow;

                MapSpots& map = GetOrCreateMap(targetMap);

                Spot* nearest = nullptr;
                for (Spot& spot : map.spots) {
                    if (spot.builtin) continue;

                    const float dx = g_pendingX - spot.x;
                    const float dy = g_pendingY - spot.y;
                    const float dz = g_pendingZ - spot.z;
                    if (sqrtf(dx * dx + dy * dy + dz * dz) < 5.0f) {
                        nearest = &spot;
                        break;
                    }
                }

                if (nearest) {
                    nearest->aims.push_back(aim);
                }
                else {
                    Spot spot;
                    spot.x = g_pendingX;
                    spot.y = g_pendingY;
                    spot.z = g_pendingZ;
                    spot.aims.push_back(aim);
                    map.spots.push_back(spot);
                }

                Save();
                g_addOpen = false;
                ImGui::CloseCurrentPopup();
            }

            if (!canSave) {
                ImGui::EndDisabled();
                ImGui::SameLine();
                if (targetMap.empty()) {
                    ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.4f, 1.0f), "Map not detected");
                }
                else {
                    ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.4f, 1.0f), "Label required");
                }
            }

            ImGui::SameLine();
            if (ImGui::Button("Cancel##nadecancel", ImVec2(120.0f, 0.0f))) {
                g_addOpen = false;
                ImGui::CloseCurrentPopup();
            }

            ImGui::EndPopup();
        }

        static void DrawDeletePopup() {
            if (!g_deleteOpen) return;

            if (!ImGui::IsPopupOpen("Delete Spot?##nadedel")) {
                ImGui::OpenPopup("Delete Spot?##nadedel");
            }

            const ImVec2 center = ImGui::GetMainViewport()->GetCenter();
            ImGui::SetNextWindowPos(center, ImGuiCond_Always, ImVec2(0.5f, 0.5f));

            if (!ImGui::BeginPopupModal("Delete Spot?##nadedel", nullptr,
                    ImGuiWindowFlags_AlwaysAutoResize)) {
                return;
            }

            const bool valid = g_deleteMap >= 0 && g_deleteMap < (int)g_maps.size()
                && g_deleteSpot >= 0 && g_deleteSpot < (int)g_maps[g_deleteMap].spots.size();

            if (valid) {
                const Spot& spot = g_maps[g_deleteMap].spots[g_deleteSpot];

                ImGui::TextUnformatted("Delete this spot and all its aim points?");
                ImGui::Spacing();
                for (const AimPoint& aim : spot.aims) {
                    ImGui::BulletText("%s  (%s)", aim.label.c_str(), TypeName(aim.type));
                }
                ImGui::Spacing();
                ImGui::Separator();

                if (ImGui::Button("Delete##confirmdel", ImVec2(120.0f, 0.0f))) {
                    g_maps[g_deleteMap].spots.erase(g_maps[g_deleteMap].spots.begin() + g_deleteSpot);
                    if (g_maps[g_deleteMap].spots.empty()) {
                        g_maps.erase(g_maps.begin() + g_deleteMap);
                    }
                    Save();
                    g_deleteOpen = false;
                    g_deleteMap = -1;
                    g_deleteSpot = -1;
                }

                ImGui::SameLine();
                if (ImGui::Button("Cancel##canceldel", ImVec2(120.0f, 0.0f))) {
                    g_deleteOpen = false;
                    g_deleteMap = -1;
                    g_deleteSpot = -1;
                }
            }
            else {
                g_deleteOpen = false;
                g_deleteMap = -1;
                g_deleteSpot = -1;
            }

            ImGui::EndPopup();
        }

        static void DrawSpotList() {
            MapSpots* map = CurrentMap();

            int builtinCount = 0;
            int userCount = 0;
            if (map) {
                for (const Spot& spot : map->spots) {
                    if (spot.builtin) ++builtinCount;
                    else ++userCount;
                }
            }

            ImGui::PushFont(Style::Medium());
            ImGui::TextUnformatted("SPOTS");
            ImGui::PopFont();
            ImGui::SameLine();
            ImGui::TextDisabled("%s  (%d built-in, %d yours)",
                g_currentMap[0] ? g_currentMap : "not in game",
                builtinCount, userCount);

            ImGui::Dummy(ImVec2(0, 4));

            if (ImGui::Button("Add spot here", ImVec2(-1.0f, 34.0f))) {
                CaptureSpot();
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip(
                    "Use your current position and view angles.\n"
                    "Your spots are saved to Documents\\lavender\\nadeHelper.");
            }

            ImGui::Dummy(ImVec2(0, 6));

            ImGui::BeginChild("##spot_list", ImVec2(0, 0), true);

            if (!map || map->spots.empty()) {
                Widgets::TextMuted("no spots for this map");
                ImGui::Dummy(ImVec2(0, 4));
                Widgets::TextMuted("stand where you throw from, aim at the target, then add a spot");
                ImGui::EndChild();
                return;
            }

            int deleteSpot = -1;
            int deleteAim = -1;

            for (int s = 0; s < (int)map->spots.size(); ++s) {
                Spot& spot = map->spots[s];
                ImGui::PushID(s);

                char header[128];
                snprintf(header, sizeof(header), "Spot %d  (%.0f, %.0f, %.0f)%s###spot%d",
                    s + 1, spot.x, spot.y, spot.z,
                    spot.builtin ? "  [built-in]" : "", s);

                if (ImGui::CollapsingHeader(header)) {
                    for (int a = 0; a < (int)spot.aims.size(); ++a) {
                        AimPoint& aim = spot.aims[a];
                        ImGui::PushID(a);

                        const ImU32 typeColor = TypeColor(aim.type);
                        ImGui::TextColored(
                            ImVec4(
                                ((typeColor >> 0) & 0xFF) / 255.0f,
                                ((typeColor >> 8) & 0xFF) / 255.0f,
                                ((typeColor >> 16) & 0xFF) / 255.0f,
                                1.0f),
                            "[%s]", TypeName(aim.type));
                        ImGui::SameLine();
                        ImGui::TextUnformatted(aim.label.c_str());
                        ImGui::SameLine();
                        ImGui::TextDisabled("%s  (p:%.1f y:%.1f)",
                            aim.throwType.c_str(), aim.pitch, aim.yaw);
                        ImGui::SameLine();
                        if (spot.builtin) {
                            ImGui::TextDisabled("built-in");
                        }
                        else if (ImGui::SmallButton("X##delaim")) {
                            deleteSpot = s;
                            deleteAim = a;
                        }

                        ImGui::PopID();
                    }

                    ImGui::Spacing();
                    if (!spot.builtin && ImGui::SmallButton("Delete entire spot##delspot")) {
                        deleteSpot = s;
                        deleteAim = -1;
                    }
                }

                ImGui::PopID();
            }

            if (deleteSpot >= 0) {
                Spot& spot = map->spots[deleteSpot];

                if (!spot.builtin) {
                    if (deleteAim >= 0 && deleteAim < (int)spot.aims.size()) {
                        spot.aims.erase(spot.aims.begin() + deleteAim);
                        if (spot.aims.empty()) {
                            map->spots.erase(map->spots.begin() + deleteSpot);
                        }
                    }
                    else {
                        map->spots.erase(map->spots.begin() + deleteSpot);
                    }

                    if (map->spots.empty()) {
                        g_maps.erase(std::remove_if(g_maps.begin(), g_maps.end(),
                            [](const MapSpots& entry) { return entry.spots.empty(); }),
                            g_maps.end());
                    }

                    Save();
                }
            }

            ImGui::EndChild();
        }

    }


    void Initialize() {
        const std::string configDir = ConfigManager::GetDirectory();

        std::filesystem::path base(configDir);
        if (base.filename() == "configs") base = base.parent_path();
        if (base.empty()) base = std::filesystem::path(configDir);

        g_userDir = (base / "nadeHelper").string();

        std::error_code ec;
        std::filesystem::create_directories(g_userDir, ec);

        Load();
        MigrateLegacyFile();
    }

    void Shutdown() {}

    bool IsEnabled() { return g_enabled; }
    void SetEnabled(bool enabled) { g_enabled = enabled; }

    bool IsVisible() { return g_visible; }
    void SetVisible(bool visible) { g_visible = visible; }

    float GetCircleRadius() { return g_circleRadius; }
    void SetCircleRadius(float radius) { g_circleRadius = std::clamp(radius, 8.0f, 80.0f); }

    float GetCircleThickness() { return g_circleThickness; }
    void SetCircleThickness(float thickness) { g_circleThickness = std::clamp(thickness, 1.0f, 5.0f); }

    float GetTextSize() { return g_textSize; }
    void SetTextSize(float size) { g_textSize = std::clamp(size, 10.0f, 24.0f); }

    bool GetFilter(int type) {
        return type >= 0 && type < 4 ? g_filter[type] : false;
    }

    void SetFilter(int type, bool enabled) {
        if (type >= 0 && type < 4) g_filter[type] = enabled;
    }

    float* GetCircleColor() { return g_circleColor; }
    void SetCircleColor(const float color[4]) {
        if (!color) return;
        for (int i = 0; i < 4; ++i) g_circleColor[i] = color[i];
    }

    float* GetActiveColor() { return g_activeColor; }
    void SetActiveColor(const float color[4]) {
        if (!color) return;
        for (int i = 0; i < 4; ++i) g_activeColor[i] = color[i];
    }

    float* GetLineColor() { return g_lineColor; }
    void SetLineColor(const float color[4]) {
        if (!color) return;
        for (int i = 0; i < 4; ++i) g_lineColor[i] = color[i];
    }

    float* GetTextColor() { return g_helpTextColor; }
    void SetTextColor(const float color[4]) {
        if (!color) return;
        for (int i = 0; i < 4; ++i) g_helpTextColor[i] = color[i];
    }

    int GetAddKey() { return g_addKey; }
    void SetAddKey(int key) { if (key >= 0) g_addKey = key; }

    int GetDeleteKey() { return g_deleteKey; }
    void SetDeleteKey(int key) { if (key >= 0) g_deleteKey = key; }

    const char* GetMapName() { return g_currentMap; }

    void Render() {
        RefreshMapName();

        const bool addDown = KeyDown(g_addKey);
        const bool deleteDown = KeyDown(g_deleteKey);

        if (g_enabled && GameFocused() && !Renderer::IsMenuOpen()) {
            if (addDown && !g_addDown) {
                CaptureSpot();
                Renderer::SetMenuOpen(true);
            }

            if (deleteDown && !g_deleteDown) {
                Vec3 origin{};
                if (GetLocalOrigin(origin)) {
                    int mapIndex = -1;
                    int spotIndex = -1;
                    FindActiveSpot(origin, mapIndex, spotIndex);
                    if (spotIndex >= 0) {
                        g_deleteMap = mapIndex;
                        g_deleteSpot = spotIndex;
                        g_deleteOpen = true;
                        Renderer::SetMenuOpen(true);
                    }
                }
            }
        }

        g_addDown = addDown;
        g_deleteDown = deleteDown;

        if (!g_enabled || !g_visible) return;

        const MapSpots* map = CurrentMap();
        if (!map) return;

        Vec3 origin{};
        if (!GetLocalOrigin(origin)) return;

        if (!CaptureFrame()) return;

        ImDrawList* drawList = ImGui::GetBackgroundDrawList();
        if (!drawList) return;

        ImFont* font = ImGui::GetFont();
        if (!font) return;

        const Vec3 camera{ origin.x, origin.y, origin.z + 64.0f };

        for (const Spot& spot : map->spots) {
            if (!SpotPassesFilter(spot)) continue;

            const bool active = PlayerInSpot(spot, origin);

            DrawGroundCircle(drawList, spot, active, font, g_textSize);

            if (active) {
                for (const AimPoint& aim : spot.aims) {
                    if (AimPassesFilter(aim)) {
                        DrawAimPoint(drawList, aim, camera, font, g_textSize);
                    }
                }
            }
        }
    }

    void DrawMenu() {
        const float totalW = ImGui::GetContentRegionAvail().x;
        const float gap = 10.0f;
        const float colW = (totalW - gap) * 0.5f;

        ImGui::BeginChild("##helper_col_left", ImVec2(colW, 0), false,
            ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

        bool enabled = g_enabled;
        bool visible = g_visible;
        float radius = g_circleRadius;
        float thickness = g_circleThickness;
        float textSize = g_textSize;
        int addKey = g_addKey;
        int deleteKey = g_deleteKey;

        Widgets::BeginCard("GRENADE HELPER", 7);

        if (Widgets::Toggle("Enabled", &enabled)) SetEnabled(enabled);
        if (Widgets::Toggle("Show in world", &visible)) SetVisible(visible);
        if (Widgets::SliderFloat("Hotspot radius", &radius, 8.0f, 80.0f, "%.0f")) {
            SetCircleRadius(radius);
        }
        if (Widgets::SliderFloat("Circle thickness", &thickness, 1.0f, 5.0f, "%.1f")) {
            SetCircleThickness(thickness);
        }
        if (Widgets::SliderFloat("Text size", &textSize, 10.0f, 24.0f, "%.0f")) {
            SetTextSize(textSize);
        }
        if (Widgets::Keybind("Add spot key", &addKey)) SetAddKey(addKey);
        if (Widgets::Keybind("Delete spot key", &deleteKey)) SetDeleteKey(deleteKey);

        Widgets::EndCard();

        bool smoke = g_filter[0];
        bool molotov = g_filter[1];
        bool frag = g_filter[2];
        bool flash = g_filter[3];

        Widgets::BeginCard("NADE FILTERS", 4);
        if (Widgets::Toggle("Smoke", &smoke)) SetFilter(0, smoke);
        if (Widgets::Toggle("Molotov", &molotov)) SetFilter(1, molotov);
        if (Widgets::Toggle("Frag", &frag)) SetFilter(2, frag);
        if (Widgets::Toggle("Flash", &flash)) SetFilter(3, flash);
        Widgets::EndCard();

        ImGui::EndChild();

        ImGui::SameLine(0.0f, gap);

        ImGui::BeginChild("##helper_col_right", ImVec2(colW, 0), false,
            ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

        float circleColor[4];
        float activeColor[4];
        float lineColor[4];
        float textColor[4];
        memcpy(circleColor, g_circleColor, sizeof(circleColor));
        memcpy(activeColor, g_activeColor, sizeof(activeColor));
        memcpy(lineColor, g_lineColor, sizeof(lineColor));
        memcpy(textColor, g_helpTextColor, sizeof(textColor));

        Widgets::BeginCard("HELPER COLORS", 4);
        if (Widgets::ColorPicker("Circle", circleColor)) SetCircleColor(circleColor);
        if (Widgets::ColorPicker("Active circle", activeColor)) SetActiveColor(activeColor);
        if (Widgets::ColorPicker("Aim line", lineColor)) SetLineColor(lineColor);
        if (Widgets::ColorPicker("Text", textColor)) SetTextColor(textColor);
        Widgets::EndCard();

        ImGui::Dummy(ImVec2(0, 6));
        DrawSpotList();

        ImGui::EndChild();
    }

    void DrawPopups() {
        if (!g_addOpen && !g_deleteOpen) return;

        ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
        ImGui::SetNextWindowSize(ImVec2(1.0f, 1.0f));
        ImGui::Begin("##nade_popup_host", nullptr,
            ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
            ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar |
            ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground |
            ImGuiWindowFlags_NoBringToFrontOnFocus);

        DrawAddPopup();
        DrawDeletePopup();

        ImGui::End();
    }

}