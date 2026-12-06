// Fjordpulse - settings and presets shared by the overlay and the settings app.
// Copyright (c) 2026 Jonas Olsen-Sund (LastJaegerVA). MIT License.
#pragma once
#include "common.h"
#include "../third_party/nlohmann/json.hpp"

using json = nlohmann::json;

namespace cfg {

struct Items {
    bool api = true, fps = true, frametime = true, low1 = true, graph = true;
    bool gpuTemp = true, gpuHotspot = true, gpuLoad = true, gpuPower = true, gpuClock = false;
    bool vram = true, cpuLoad = true, cpuClock = true, ram = true, time = false;
};

struct Preset {
    std::string id = "full", name = "Full stats", theme = "classic";
    double scale = 1.0;      // 0.6 .. 2.5
    int opacity = 50;        // background opacity, 0 .. 100
    int monitor = 0;         // 0 = primary, otherwise 1-based index in EnumDisplayMonitors order
    std::string anchor = "tl"; // tl tc tr ml mc mr bl bc br
    int x = 16, y = 16;      // offset from the anchor, towards the inside of the screen
    Items items;
};

struct GameRule {
    std::string exe;     // lower-case file name, e.g. "cyberpunk2077.exe"
    std::string preset;  // preset id
};

struct Config {
    std::string activePreset = "full";
    std::vector<Preset> presets;
    std::vector<GameRule> gameRules;
    bool enabled = true;     // overlay shown
    bool gamesOnly = false;  // only show over fullscreen games
    bool trayIcon = true;
    bool hotkeys = true;
    bool autostart = false;
    std::string language = "auto";
    std::string appTheme = "midnight";
    bool updateCheck = true;
    // Keyboard shortcuts, e.g. "Ctrl+Shift+F10". Ctrl+Shift+F10..F12 are not used by Windows,
    // AMD Adrenalin, NVIDIA, Steam, Discord or the Xbox Game Bar by default.
    std::string keyToggle = "Ctrl+Shift+F10", keyMove = "Ctrl+Shift+F11", keyBench = "Ctrl+Shift+F12";
};

// Parses "Ctrl+Shift+F10" into RegisterHotKey modifiers and a virtual-key code.
bool ParseHotkey(const std::string& text, UINT& mods, UINT& vk);

std::wstring Dir();           // %APPDATA%\Fjordpulse
std::wstring SettingsPath();  // ...\settings.json
std::wstring StatusPath();    // ...\status.json
std::wstring BenchmarkDir();  // Documents\Fjordpulse\Benchmarks

Config Defaults();
Config FromJson(const json& j);
json ToJson(const Config& c);
Config Load();                       // returns defaults if missing or broken
bool Save(const Config& c);
bool SaveJsonText(const std::string& text); // validates and normalises before writing
const Preset& PresetFor(const Config& c, const std::wstring& exeLower);

std::string Narrow(const std::wstring& w);
std::wstring Widen(const std::string& s);
bool ReadFile(const std::wstring& path, std::string& out);
bool WriteFileAtomic(const std::wstring& path, const std::string& data);

// Window message used by the settings app to talk to the overlay (allowed through UIPI).
UINT CommandMessage();
enum Command : WPARAM { CmdReload = 1, CmdQuit = 2, CmdMoveMode = 3, CmdToggle = 4 };
constexpr wchar_t kOverlayWindowClass[] = L"FjordpulseOverlayWindow";
constexpr wchar_t kOverlayMutex[] = L"Local\\FjordpulseOverlayRunning";
constexpr wchar_t kSettingsMutex[] = L"Local\\FjordpulseSettingsRunning";
constexpr wchar_t kTaskName[] = L"Fjordpulse Overlay";

} // namespace cfg
