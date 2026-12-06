// Fjordpulse - settings and presets.
// Copyright (c) 2026 Jonas Olsen-Sund (LastJaegerVA). MIT License.
#include "config.h"
#include <shlobj.h>
#include <knownfolders.h>

namespace cfg {

namespace {

std::wstring KnownFolder(REFKNOWNFOLDERID id) {
    PWSTR p = nullptr;
    std::wstring out;
    if (SUCCEEDED(SHGetKnownFolderPath(id, KF_FLAG_CREATE, nullptr, &p)) && p) out = p;
    if (p) CoTaskMemFree(p);
    return out;
}

void EnsureDir(const std::wstring& d) {
    if (d.empty()) return;
    SHCreateDirectoryExW(nullptr, d.c_str(), nullptr);
}

const char* kAnchors[] = {"tl", "tc", "tr", "ml", "mc", "mr", "bl", "bc", "br"};

std::string CleanAnchor(const std::string& a) {
    for (auto k : kAnchors) if (a == k) return a;
    return "tl";
}

json ItemsToJson(const Items& i) {
    return json{{"api", i.api}, {"fps", i.fps}, {"frametime", i.frametime}, {"low1", i.low1}, {"graph", i.graph},
                {"gpuTemp", i.gpuTemp}, {"gpuHotspot", i.gpuHotspot}, {"gpuLoad", i.gpuLoad}, {"gpuPower", i.gpuPower},
                {"gpuClock", i.gpuClock}, {"vram", i.vram}, {"cpuLoad", i.cpuLoad}, {"cpuClock", i.cpuClock},
                {"ram", i.ram}, {"time", i.time}};
}

Items ItemsFromJson(const json& j, const Items& d) {
    Items i = d;
    if (!j.is_object()) return i;
    auto b = [&](const char* k, bool def) { return j.contains(k) && j[k].is_boolean() ? j[k].get<bool>() : def; };
    i.api = b("api", d.api); i.fps = b("fps", d.fps); i.frametime = b("frametime", d.frametime);
    i.low1 = b("low1", d.low1); i.graph = b("graph", d.graph); i.gpuTemp = b("gpuTemp", d.gpuTemp);
    i.gpuHotspot = b("gpuHotspot", d.gpuHotspot); i.gpuLoad = b("gpuLoad", d.gpuLoad); i.gpuPower = b("gpuPower", d.gpuPower);
    i.gpuClock = b("gpuClock", d.gpuClock); i.vram = b("vram", d.vram); i.cpuLoad = b("cpuLoad", d.cpuLoad);
    i.cpuClock = b("cpuClock", d.cpuClock); i.ram = b("ram", d.ram); i.time = b("time", d.time);
    return i;
}

template <typename T>
T Get(const json& j, const char* k, T def) {
    try {
        if (j.is_object() && j.contains(k) && !j[k].is_null()) return j[k].get<T>();
    } catch (...) {}
    return def;
}

} // namespace

std::string Narrow(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), s.data(), n, nullptr, nullptr);
    return s;
}

std::wstring Widen(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), n);
    return w;
}

std::wstring Dir() {
    std::wstring d = KnownFolder(FOLDERID_RoamingAppData) + L"\\Fjordpulse";
    EnsureDir(d);
    return d;
}
std::wstring SettingsPath() { return Dir() + L"\\settings.json"; }
std::wstring StatusPath() { return Dir() + L"\\status.json"; }
std::wstring BenchmarkDir() {
    std::wstring d = KnownFolder(FOLDERID_Documents) + L"\\Fjordpulse\\Benchmarks";
    EnsureDir(d);
    return d;
}

Config Defaults() {
    Config c;
    Preset full;
    full.id = "full";
    full.name = "Full stats";
    c.presets.push_back(full);

    Preset minimal;
    minimal.id = "minimal";
    minimal.name = "Minimal FPS";
    minimal.opacity = 35;
    minimal.items = Items{};
    minimal.items.graph = false;
    minimal.items.gpuTemp = minimal.items.gpuHotspot = minimal.items.gpuLoad = minimal.items.gpuPower = false;
    minimal.items.vram = minimal.items.cpuLoad = minimal.items.cpuClock = minimal.items.ram = false;
    c.presets.push_back(minimal);

    Preset bench;
    bench.id = "benchmark";
    bench.name = "Benchmark";
    bench.theme = "nordlys";
    bench.items.gpuClock = true;
    bench.items.time = true;
    c.presets.push_back(bench);

    c.activePreset = "full";
    return c;
}

Config FromJson(const json& j) {
    Config d = Defaults();
    if (!j.is_object()) return d;
    Config c;
    c.activePreset = Get<std::string>(j, "activePreset", d.activePreset);
    if (j.contains("presets") && j["presets"].is_array()) {
        for (auto& p : j["presets"]) {
            if (!p.is_object()) continue;
            Preset x;
            x.id = Get<std::string>(p, "id", "");
            if (x.id.empty()) continue;
            x.name = Get<std::string>(p, "name", x.id);
            x.theme = Get<std::string>(p, "theme", "classic");
            x.scale = std::clamp(Get<double>(p, "scale", 1.0), 0.6, 2.5);
            x.opacity = std::clamp(Get<int>(p, "opacity", 50), 0, 100);
            x.monitor = std::max(0, Get<int>(p, "monitor", 0));
            x.anchor = CleanAnchor(Get<std::string>(p, "anchor", "tl"));
            x.x = std::clamp(Get<int>(p, "x", 16), -10000, 10000);
            x.y = std::clamp(Get<int>(p, "y", 16), -10000, 10000);
            x.items = ItemsFromJson(p.contains("items") ? p["items"] : json(), Items{});
            c.presets.push_back(x);
        }
    }
    if (c.presets.empty()) c.presets = d.presets;
    bool found = false;
    for (auto& p : c.presets) found |= p.id == c.activePreset;
    if (!found) c.activePreset = c.presets.front().id;

    if (j.contains("gameRules") && j["gameRules"].is_array()) {
        for (auto& r : j["gameRules"]) {
            GameRule g;
            g.exe = Get<std::string>(r, "exe", "");
            g.preset = Get<std::string>(r, "preset", "");
            std::transform(g.exe.begin(), g.exe.end(), g.exe.begin(), [](unsigned char ch) { return (char)tolower(ch); });
            if (!g.exe.empty() && !g.preset.empty()) c.gameRules.push_back(g);
        }
    }
    json g = j.contains("general") ? j["general"] : json::object();
    c.enabled = Get<bool>(g, "enabled", d.enabled);
    c.gamesOnly = Get<bool>(g, "gamesOnly", d.gamesOnly);
    c.trayIcon = Get<bool>(g, "trayIcon", d.trayIcon);
    c.hotkeys = Get<bool>(g, "hotkeys", d.hotkeys);
    c.autostart = Get<bool>(g, "autostart", d.autostart);
    c.language = Get<std::string>(g, "language", d.language);
    c.appTheme = Get<std::string>(g, "appTheme", d.appTheme);
    c.updateCheck = Get<bool>(g, "updateCheck", d.updateCheck);
    UINT m, v;
    std::string k;
    k = Get<std::string>(g, "keyToggle", d.keyToggle); c.keyToggle = ParseHotkey(k, m, v) ? k : d.keyToggle;
    k = Get<std::string>(g, "keyMove", d.keyMove);     c.keyMove = ParseHotkey(k, m, v) ? k : d.keyMove;
    k = Get<std::string>(g, "keyBench", d.keyBench);   c.keyBench = ParseHotkey(k, m, v) ? k : d.keyBench;
    return c;
}

json ToJson(const Config& c) {
    json presets = json::array();
    for (auto& p : c.presets)
        presets.push_back(json{{"id", p.id}, {"name", p.name}, {"theme", p.theme}, {"scale", p.scale},
                               {"opacity", p.opacity}, {"monitor", p.monitor}, {"anchor", p.anchor}, {"x", p.x},
                               {"y", p.y}, {"items", ItemsToJson(p.items)}});
    json rules = json::array();
    for (auto& r : c.gameRules) rules.push_back(json{{"exe", r.exe}, {"preset", r.preset}});
    return json{{"version", 1},
                {"activePreset", c.activePreset},
                {"presets", presets},
                {"gameRules", rules},
                {"general", {{"enabled", c.enabled}, {"gamesOnly", c.gamesOnly}, {"trayIcon", c.trayIcon},
                             {"hotkeys", c.hotkeys}, {"autostart", c.autostart}, {"language", c.language},
                             {"appTheme", c.appTheme}, {"updateCheck", c.updateCheck}, {"keyToggle", c.keyToggle},
                             {"keyMove", c.keyMove}, {"keyBench", c.keyBench}}}};
}

bool ReadFile(const std::wstring& path, std::string& out) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER sz{};
    GetFileSizeEx(h, &sz);
    if (sz.QuadPart > 16 * 1024 * 1024) { CloseHandle(h); return false; }
    out.resize((size_t)sz.QuadPart);
    DWORD got = 0;
    BOOL ok = out.empty() || ::ReadFile(h, out.data(), (DWORD)out.size(), &got, nullptr);
    CloseHandle(h);
    if (!ok) return false;
    out.resize(got);
    return true;
}

bool WriteFileAtomic(const std::wstring& path, const std::string& data) {
    std::wstring tmp = path + L".tmp";
    HANDLE h = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD wrote = 0;
    BOOL ok = WriteFile(h, data.data(), (DWORD)data.size(), &wrote, nullptr) && wrote == data.size();
    FlushFileBuffers(h);
    CloseHandle(h);
    if (!ok) { DeleteFileW(tmp.c_str()); return false; }
    return MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
}

Config Load() {
    std::string text;
    if (!ReadFile(SettingsPath(), text)) return Defaults();
    json j = json::parse(text, nullptr, false);
    if (j.is_discarded()) return Defaults();
    return FromJson(j);
}

bool Save(const Config& c) { return WriteFileAtomic(SettingsPath(), ToJson(c).dump(2)); }

bool SaveJsonText(const std::string& text) {
    json j = json::parse(text, nullptr, false);
    if (j.is_discarded() || !j.is_object()) return false;
    return Save(FromJson(j));
}

const Preset& PresetFor(const Config& c, const std::wstring& exeLower) {
    std::string exe = Narrow(exeLower);
    std::string want = c.activePreset;
    if (!exe.empty())
        for (auto& r : c.gameRules)
            if (r.exe == exe) { want = r.preset; break; }
    for (auto& p : c.presets) if (p.id == want) return p;
    for (auto& p : c.presets) if (p.id == c.activePreset) return p;
    return c.presets.front();
}

bool ParseHotkey(const std::string& text, UINT& mods, UINT& vk) {
    mods = 0;
    vk = 0;
    size_t start = 0;
    while (start <= text.size()) {
        size_t plus = text.find('+', start);
        std::string t = text.substr(start, plus == std::string::npos ? std::string::npos : plus - start);
        start = plus == std::string::npos ? text.size() + 1 : plus + 1;
        if (t == "Ctrl") mods |= MOD_CONTROL;
        else if (t == "Shift") mods |= MOD_SHIFT;
        else if (t == "Alt") mods |= MOD_ALT;
        else if (t == "Win") mods |= MOD_WIN;
        else if (vk) return false; // only one key
        else if (t.size() == 1 && ((t[0] >= 'A' && t[0] <= 'Z') || (t[0] >= '0' && t[0] <= '9'))) vk = (UINT)t[0];
        else if (t.size() >= 2 && t[0] == 'F' && std::all_of(t.begin() + 1, t.end(), ::isdigit)) {
            int n = atoi(t.c_str() + 1);
            if (n < 1 || n > 24) return false;
            vk = VK_F1 + n - 1;
        }
        else if (t == "Insert") vk = VK_INSERT;
        else if (t == "Delete") vk = VK_DELETE;
        else if (t == "Home") vk = VK_HOME;
        else if (t == "End") vk = VK_END;
        else if (t == "PageUp") vk = VK_PRIOR;
        else if (t == "PageDown") vk = VK_NEXT;
        else if (t == "Pause") vk = VK_PAUSE;
        else if (t == "ScrollLock") vk = VK_SCROLL;
        else return false;
    }
    // need a key and at least one modifier, so normal typing in games is never caught
    return vk != 0 && mods != 0;
}

UINT CommandMessage() {
    static UINT msg = RegisterWindowMessageW(L"Fjordpulse.Command.v1");
    return msg;
}

} // namespace cfg
