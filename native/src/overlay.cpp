// Fjordpulse Overlay - the background program that draws the in-game stats.
// Runs on its own; the Fjordpulse app only edits settings.json and sends simple commands.
// Copyright (c) 2026 Jonas Olsen-Sund (LastJaegerVA). MIT License.
#include "common.h"
#include "config.h"
#include "frames.h"
#include "sensors.h"
#include <d2d1.h>
#include <dwrite.h>
#include <shellapi.h>
#include <shlobj.h>
#include <cmath>
#include <ctime>

#include "../res/resource.h"

namespace {

// ------------------------------------------------------------------ themes
struct Theme {
    const char* id;
    uint32_t bg, value, unit, big;
    uint32_t lFps, lGpu, lVram, lCpu, lRam, lTime;
    uint32_t graph, spike, shadow;
    float shadowAlpha;
};

// Classic follows the look of RivaTuner's overlay; the rest use the Fjord family palette
// (same names and accents as Runfjord / Nightdock themes).
const Theme kThemes[] = {
    {"classic",   0x080A0E, 0xFFB340, 0xFFD9A0, 0xFFFFFF, 0xFFFFFF, 0x7DFF7A, 0xC6FF5C, 0x5CC8FF, 0xFF8FF0, 0xFFFFFF, 0x7DFF7A, 0xFF5A4A, 0x000000, 0.9f},
    {"mono",      0x000000, 0xFFFFFF, 0xC8C8C8, 0xFFFFFF, 0xFFFFFF, 0xFFFFFF, 0xFFFFFF, 0xFFFFFF, 0xFFFFFF, 0xFFFFFF, 0xFFFFFF, 0xFF6060, 0x000000, 0.9f},
    {"midnight",  0x161A24, 0xE8EBF4, 0xA3ABC2, 0xE8EBF4, 0x9C90FF, 0x9C90FF, 0x9C90FF, 0x9C90FF, 0x9C90FF, 0x9C90FF, 0x7C6CFF, 0xFF5A6A, 0x000000, 0.8f},
    {"nordlys",   0x16212C, 0xE4EEF5, 0x9FB3C4, 0xE4EEF5, 0x3FD6B8, 0x3FD6B8, 0x3FD6B8, 0x3FD6B8, 0x3FD6B8, 0x3FD6B8, 0x3FD6B8, 0xFF6B6B, 0x000000, 0.8f},
    {"fjordnatt", 0x151D35, 0xE6EBFA, 0xA4AFD0, 0xE6EBFA, 0x7AA2FF, 0x7AA2FF, 0x7AA2FF, 0x7AA2FF, 0x7AA2FF, 0x7AA2FF, 0x7AA2FF, 0xFF6B7A, 0x000000, 0.8f},
    {"havdyp",    0x0C2229, 0xE0F4F5, 0x94C2C6, 0xE0F4F5, 0x2EC4C4, 0x2EC4C4, 0x2EC4C4, 0x2EC4C4, 0x2EC4C4, 0x2EC4C4, 0x2EC4C4, 0xFF6B6B, 0x000000, 0.8f},
    {"forest",    0x16201B, 0xE5EFE9, 0xA1B6AA, 0xE5EFE9, 0x4FC77F, 0x4FC77F, 0x4FC77F, 0x4FC77F, 0x4FC77F, 0x4FC77F, 0x4FC77F, 0xFF6B5A, 0x000000, 0.8f},
    {"ember",     0x211A15, 0xF3EBE4, 0xC2AD9C, 0xF3EBE4, 0xFF8A3D, 0xFF8A3D, 0xFF8A3D, 0xFF8A3D, 0xFF8A3D, 0xFF8A3D, 0xFF8A3D, 0xFF4F4F, 0x000000, 0.8f},
    {"synthwave", 0x1D1533, 0xF2EAFF, 0xB7A6D9, 0xF2EAFF, 0xFF4FA3, 0xFF4FA3, 0xFF4FA3, 0xFF4FA3, 0xFF4FA3, 0xFF4FA3, 0xFF4FA3, 0xFFD24F, 0x000000, 0.8f},
    {"nebula",    0x170F29, 0xF0E9FF, 0xB3A3D6, 0xF0E9FF, 0xB06BFF, 0xB06BFF, 0xB06BFF, 0xB06BFF, 0xB06BFF, 0xB06BFF, 0xB06BFF, 0xFF6B8A, 0x000000, 0.8f},
    {"terminal",  0x0C120E, 0xC8F7D4, 0x86C99A, 0xC8F7D4, 0x33E070, 0x33E070, 0x33E070, 0x33E070, 0x33E070, 0x33E070, 0x33E070, 0xFF5A4A, 0x000000, 0.8f},
    {"contrast",  0x000000, 0xFFFFFF, 0xE6E6E6, 0xFFFFFF, 0xFFD400, 0xFFD400, 0xFFD400, 0xFFD400, 0xFFD400, 0xFFD400, 0xFFD400, 0xFF4040, 0x000000, 1.0f},
    {"fjord",     0xFBFDFF, 0x122333, 0x3F566B, 0x122333, 0x2A78D4, 0x2A78D4, 0x2A78D4, 0x2A78D4, 0x2A78D4, 0x2A78D4, 0x2A78D4, 0xD43A3A, 0xFFFFFF, 0.7f},
};

const Theme& ThemeById(const std::string& id) {
    for (auto& t : kThemes) if (id == t.id) return t;
    return kThemes[0];
}

D2D1_COLOR_F Col(uint32_t rgb, float a = 1.f) {
    return D2D1_COLOR_F{((rgb >> 16) & 0xFF) / 255.f, ((rgb >> 8) & 0xFF) / 255.f, (rgb & 0xFF) / 255.f, a};
}

// ------------------------------------------------------------------ strings
bool g_norwegian = false;
const wchar_t* T(const wchar_t* en, const wchar_t* nb) { return g_norwegian ? nb : en; }

// ------------------------------------------------------------------ state
HINSTANCE g_inst;
HWND g_hwnd;
cfg::Config g_cfg;
FILETIME g_cfgTime{};
FrameMonitor g_frames;
Sensors g_sensors;
std::wstring g_fpsError;
bool g_moveMode = false, g_dragging = false, g_visible = false;
bool g_taskExists = false;
UINT g_taskbarCreated = 0;
NOTIFYICONDATAW g_nid{};
bool g_trayAdded = false;
HICON g_icon = nullptr;

// target process
DWORD g_targetPid = 0;
std::wstring g_targetExe;   // lower-case file name
std::wstring g_targetName;  // display name without .exe
bool g_targetFullscreen = false;
FrameStats g_stats;          // latest (graph)
FrameStats g_shown;          // numbers on screen, refreshed 4x per second
ULONGLONG g_lastShown = 0, g_lastLows = 0;
SensorData g_sensorData;

std::string g_hotkeyState;              // what is registered now, to skip needless work
std::vector<std::string> g_hotkeysTaken; // shortcuts another program already uses

// benchmark
bool g_benchOn = false;
ULONGLONG g_benchStart = 0;
std::wstring g_benchGame;
GfxApi g_benchApi = GfxApi::Unknown;
BenchmarkResult g_benchResult;
ULONGLONG g_benchResultUntil = 0;
std::wstring g_benchFile;

// ------------------------------------------------------------------ rendering resources
ID2D1Factory* g_d2d = nullptr;
IDWriteFactory* g_dw = nullptr;
ID2D1DCRenderTarget* g_rt = nullptr;
ID2D1SolidColorBrush* g_brush = nullptr;
ID2D1StrokeStyle* g_dash = nullptr;
HDC g_memDC = nullptr;
HBITMAP g_dib = nullptr, g_oldBmp = nullptr;
int g_dibW = 0, g_dibH = 0;

struct Font {
    IDWriteTextFormat* f = nullptr;
    float baseline = 0, height = 0;
};
Font g_fLabel, g_fValue, g_fBig, g_fUnit, g_fMsg;
float g_fontScale = -1;
std::unordered_map<std::wstring, float> g_widthCache[5];

template <typename T> void Release(T*& p) { if (p) { p->Release(); p = nullptr; } }

float Measure(Font& f, const std::wstring& s, int cacheSlot = -1) {
    if (s.empty()) return 0;
    if (cacheSlot >= 0) {
        auto it = g_widthCache[cacheSlot].find(s);
        if (it != g_widthCache[cacheSlot].end()) return it->second;
    }
    IDWriteTextLayout* l = nullptr;
    float w = 0;
    if (SUCCEEDED(g_dw->CreateTextLayout(s.c_str(), (UINT32)s.size(), f.f, 8192, 8192, &l))) {
        DWRITE_TEXT_METRICS m{};
        l->GetMetrics(&m);
        w = m.widthIncludingTrailingWhitespace;
        l->Release();
    }
    if (cacheSlot >= 0) g_widthCache[cacheSlot][s] = w;
    return w;
}

bool MakeFont(Font& out, float size, DWRITE_FONT_WEIGHT weight) {
    Release(out.f);
    if (FAILED(g_dw->CreateTextFormat(L"Bahnschrift", nullptr, weight, DWRITE_FONT_STYLE_NORMAL,
                                      DWRITE_FONT_STRETCH_NORMAL, size, L"en-us", &out.f)))
        return false;
    out.f->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    IDWriteTextLayout* l = nullptr;
    if (SUCCEEDED(g_dw->CreateTextLayout(L"0", 1, out.f, 1000, 1000, &l))) {
        DWRITE_LINE_METRICS lm{};
        UINT32 n = 0;
        l->GetLineMetrics(&lm, 1, &n);
        out.baseline = lm.baseline;
        out.height = lm.height;
        l->Release();
    }
    return true;
}

void EnsureFonts(float s) {
    if (std::fabs(s - g_fontScale) < 0.001f) return;
    g_fontScale = s;
    for (auto& c : g_widthCache) c.clear();
    MakeFont(g_fLabel, 17 * s, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    MakeFont(g_fValue, 19 * s, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    MakeFont(g_fBig, 30 * s, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    MakeFont(g_fUnit, 11 * s, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    MakeFont(g_fMsg, 13 * s, DWRITE_FONT_WEIGHT_SEMI_BOLD);
}

bool EnsureTarget() {
    if (g_rt) return true;
    D2D1_RENDER_TARGET_PROPERTIES p{};
    p.type = D2D1_RENDER_TARGET_TYPE_DEFAULT;
    p.pixelFormat.format = DXGI_FORMAT_B8G8R8A8_UNORM;
    p.pixelFormat.alphaMode = D2D1_ALPHA_MODE_PREMULTIPLIED;
    p.dpiX = 96;
    p.dpiY = 96;
    p.usage = D2D1_RENDER_TARGET_USAGE_GDI_COMPATIBLE;
    p.minLevel = D2D1_FEATURE_LEVEL_DEFAULT;
    if (FAILED(g_d2d->CreateDCRenderTarget(&p, &g_rt))) return false;
    g_rt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    g_rt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    g_rt->CreateSolidColorBrush(Col(0xFFFFFF), &g_brush);
    return true;
}

void EnsureDib(int w, int h) {
    if (w == g_dibW && h == g_dibH && g_dib) return;
    if (!g_memDC) g_memDC = CreateCompatibleDC(nullptr);
    if (g_dib) { SelectObject(g_memDC, g_oldBmp); DeleteObject(g_dib); g_dib = nullptr; }
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    g_dib = CreateDIBSection(g_memDC, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    g_oldBmp = (HBITMAP)SelectObject(g_memDC, g_dib);
    g_dibW = w;
    g_dibH = h;
}

// ------------------------------------------------------------------ helpers
std::wstring Num(double v, int decimals = 0) {
    wchar_t b[32];
    swprintf(b, 32, L"%.*f", decimals, v);
    return b;
}

std::wstring ExeOf(DWORD pid) {
    static std::unordered_map<DWORD, std::wstring> cache;
    auto it = cache.find(pid);
    if (it != cache.end()) return it->second;
    std::wstring name;
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (h) {
        wchar_t buf[MAX_PATH];
        DWORD n = MAX_PATH;
        if (QueryFullProcessImageNameW(h, 0, buf, &n)) {
            name = buf;
            size_t s = name.find_last_of(L"\\/");
            if (s != std::wstring::npos) name = name.substr(s + 1);
            for (auto& c : name) c = (wchar_t)towlower(c);
        }
        CloseHandle(h);
    }
    if (cache.size() > 512) cache.clear();
    cache[pid] = name;
    return name;
}

std::wstring DisplayName(const std::wstring& exe) {
    std::wstring n = exe;
    if (n.size() > 4 && n.compare(n.size() - 4, 4, L".exe") == 0) n.resize(n.size() - 4);
    return n;
}

HMONITOR MonitorByIndex(int index) {
    if (index <= 0) return MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY);
    struct Ctx { int want, cur; HMONITOR found; } ctx{index, 0, nullptr};
    EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR m, HDC, LPRECT, LPARAM lp) -> BOOL {
        auto c = reinterpret_cast<Ctx*>(lp);
        if (++c->cur == c->want) { c->found = m; return FALSE; }
        return TRUE;
    }, (LPARAM)&ctx);
    return ctx.found ? ctx.found : MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY);
}

int MonitorIndexOf(HMONITOR mon) {
    if (mon == MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY)) return 0;
    struct Ctx { HMONITOR want; int cur, found; } ctx{mon, 0, 0};
    EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR m, HDC, LPRECT, LPARAM lp) -> BOOL {
        auto c = reinterpret_cast<Ctx*>(lp);
        ++c->cur;
        if (m == c->want) { c->found = c->cur; return FALSE; }
        return TRUE;
    }, (LPARAM)&ctx);
    return ctx.found;
}

RECT MonitorRect(HMONITOR m) {
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(m, &mi);
    return mi.rcMonitor;
}

float MonitorScale(HMONITOR m) {
    typedef HRESULT(WINAPI * GetDpiForMonitorFn)(HMONITOR, int, UINT*, UINT*);
    static auto fn = (GetDpiForMonitorFn)(void*)GetProcAddress(LoadLibraryW(L"shcore.dll"), "GetDpiForMonitor");
    UINT dx = 96, dy = 96;
    if (fn && SUCCEEDED(fn(m, 0, &dx, &dy))) return dx / 96.f;
    return 1.f;
}

void RunHidden(const std::wstring& cmdLine, DWORD* exitCode = nullptr) {
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    std::wstring cmd = cmdLine;
    if (CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        WaitForSingleObject(pi.hProcess, 15000);
        if (exitCode) GetExitCodeProcess(pi.hProcess, exitCode);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    } else if (exitCode) {
        *exitCode = 1;
    }
}

std::wstring XmlEscape(const std::wstring& s) {
    std::wstring o;
    for (wchar_t c : s) {
        switch (c) {
        case L'&': o += L"&amp;"; break;
        case L'<': o += L"&lt;"; break;
        case L'>': o += L"&gt;"; break;
        case L'"': o += L"&quot;"; break;
        default: o += c;
        }
    }
    return o;
}

std::wstring SelfPath() {
    wchar_t buf[MAX_PATH];
    GetModuleFileNameW(nullptr, buf, MAX_PATH);
    return buf;
}

bool TaskExists() {
    DWORD code = 1;
    RunHidden(L"schtasks.exe /Query /TN \"" + std::wstring(cfg::kTaskName) + L"\"", &code);
    return code == 0;
}

// Start with Windows through Task Scheduler, so the overlay starts with admin rights without a prompt.
void ApplyAutostart(bool on) {
    if (on == g_taskExists) return;
    if (!on) {
        RunHidden(L"schtasks.exe /Delete /F /TN \"" + std::wstring(cfg::kTaskName) + L"\"");
        g_taskExists = TaskExists();
        return;
    }
    wchar_t user[256] = {}, domain[256] = {};
    GetEnvironmentVariableW(L"USERNAME", user, 256);
    GetEnvironmentVariableW(L"USERDOMAIN", domain, 256);
    std::wstring who = XmlEscape(std::wstring(domain) + L"\\" + user);
    std::wstring xml =
        L"<?xml version=\"1.0\" encoding=\"UTF-16\"?>\r\n"
        L"<Task version=\"1.2\" xmlns=\"http://schemas.microsoft.com/windows/2004/02/mit/task\">\r\n"
        L"<RegistrationInfo><Author>LastJaegerVA</Author><Description>Starts the Fjordpulse overlay when you sign in.</Description></RegistrationInfo>\r\n"
        L"<Triggers><LogonTrigger><Enabled>true</Enabled><UserId>" + who + L"</UserId><Delay>PT5S</Delay></LogonTrigger></Triggers>\r\n"
        L"<Principals><Principal id=\"Author\"><UserId>" + who + L"</UserId><LogonType>InteractiveToken</LogonType><RunLevel>HighestAvailable</RunLevel></Principal></Principals>\r\n"
        L"<Settings><MultipleInstancesPolicy>IgnoreNew</MultipleInstancesPolicy><DisallowStartIfOnBatteries>false</DisallowStartIfOnBatteries>"
        L"<StopIfGoingOnBatteries>false</StopIfGoingOnBatteries><ExecutionTimeLimit>PT0S</ExecutionTimeLimit><Priority>5</Priority>"
        L"<AllowStartOnDemand>true</AllowStartOnDemand><AllowHardTerminate>true</AllowHardTerminate></Settings>\r\n"
        L"<Actions Context=\"Author\"><Exec><Command>\"" + XmlEscape(SelfPath()) + L"\"</Command></Exec></Actions>\r\n"
        L"</Task>\r\n";
    wchar_t tmp[MAX_PATH];
    GetTempPathW(MAX_PATH, tmp);
    std::wstring path = std::wstring(tmp) + L"fjordpulse-task.xml";
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY, nullptr);
    if (h != INVALID_HANDLE_VALUE) {
        DWORD w;
        const wchar_t bom = 0xFEFF;
        WriteFile(h, &bom, 2, &w, nullptr);
        WriteFile(h, xml.data(), (DWORD)(xml.size() * sizeof(wchar_t)), &w, nullptr);
        CloseHandle(h);
        RunHidden(L"schtasks.exe /Create /F /TN \"" + std::wstring(cfg::kTaskName) + L"\" /XML \"" + path + L"\"");
        DeleteFileW(path.c_str());
    }
    g_taskExists = TaskExists();
}

// ------------------------------------------------------------------ settings
bool SettingsChanged() {
    WIN32_FILE_ATTRIBUTE_DATA a{};
    if (!GetFileAttributesExW(cfg::SettingsPath().c_str(), GetFileExInfoStandard, &a)) return false;
    if (CompareFileTime(&a.ftLastWriteTime, &g_cfgTime) == 0) return false;
    g_cfgTime = a.ftLastWriteTime;
    return true;
}

void UpdateTray();
void RegisterHotkeys();

void ReloadSettings() {
    g_cfg = cfg::Load();
    if (g_cfg.language == "nb") g_norwegian = true;
    else if (g_cfg.language == "en") g_norwegian = false;
    else {
        LANGID l = GetUserDefaultUILanguage();
        g_norwegian = PRIMARYLANGID(l) == LANG_NORWEGIAN;
    }
    ApplyAutostart(g_cfg.autostart);
    UpdateTray();
    RegisterHotkeys();
}

void SaveSettings() {
    cfg::Save(g_cfg);
    SettingsChanged(); // swallow our own change
}

const cfg::Preset& CurrentPreset() { return cfg::PresetFor(g_cfg, g_targetExe); }

cfg::Preset* MutableCurrentPreset() {
    const cfg::Preset& p = CurrentPreset();
    for (auto& x : g_cfg.presets) if (x.id == p.id) return &x;
    return nullptr;
}

// ------------------------------------------------------------------ target
void UpdateTarget() {
    HWND fg = GetForegroundWindow();
    DWORD pid = 0;
    if (fg) GetWindowThreadProcessId(fg, &pid);
    if (pid == GetCurrentProcessId()) return;
    std::wstring exe = pid ? ExeOf(pid) : L"";
    if (exe == L"applicationframehost.exe") {
        // UWP games: the real process owns a child window.
        struct Ctx { DWORD host, found; } ctx{pid, 0};
        EnumChildWindows(fg, [](HWND w, LPARAM lp) -> BOOL {
            auto c = reinterpret_cast<Ctx*>(lp);
            DWORD p = 0;
            GetWindowThreadProcessId(w, &p);
            if (p && p != c->host) { c->found = p; return FALSE; }
            return TRUE;
        }, (LPARAM)&ctx);
        if (ctx.found) { pid = ctx.found; exe = ExeOf(pid); }
    }
    g_targetPid = pid;
    g_targetExe = exe;
    g_targetName = DisplayName(exe);

    g_targetFullscreen = false;
    if (fg) {
        RECT wr{};
        GetWindowRect(fg, &wr);
        RECT mr = MonitorRect(MonitorFromWindow(fg, MONITOR_DEFAULTTONEAREST));
        g_targetFullscreen = wr.left <= mr.left && wr.top <= mr.top && wr.right >= mr.right && wr.bottom >= mr.bottom;
    }
}

// ------------------------------------------------------------------ overlay content
enum class FontKind { Value, Big };
struct Item {
    std::wstring value, unit, tmpl;
    FontKind kind = FontKind::Value;
    uint32_t color = 0;
};
struct Row {
    enum Type { Stats, Graph, Message } type = Stats;
    std::wstring label;
    uint32_t labelColor = 0;
    std::vector<Item> items;
    std::wstring msg;
    uint32_t msgColor = 0;
};

void AddWrapped(std::vector<Row>& rows, const std::wstring& label, uint32_t color, std::vector<Item> items) {
    if (items.empty()) return;
    for (size_t i = 0; i < items.size(); i += 4) {
        Row r;
        r.label = i == 0 ? label : L"";
        r.labelColor = color;
        r.items.assign(items.begin() + i, items.begin() + std::min(items.size(), i + 4));
        rows.push_back(std::move(r));
    }
}

std::vector<Row> BuildRows(const cfg::Preset& p, const Theme& th) {
    std::vector<Row> rows;
    const auto& it = p.items;
    const bool active = g_shown.active;

    if (it.fps || it.frametime || it.low1) {
        std::vector<Item> v;
        if (it.fps) v.push_back({active ? Num(g_shown.fps) : L"–", L"FPS", L"0000", FontKind::Big, th.big});
        if (it.frametime) v.push_back({active ? Num(g_shown.frameTimeMs, 1) : L"–", L"ms", L"00.0", FontKind::Value, th.value});
        if (it.low1) v.push_back({active && g_shown.low1 > 0 ? Num(g_shown.low1) : L"–", L"1% low", L"0000", FontKind::Value, th.value});
        std::wstring label = (it.api && active) ? GfxApiName(g_shown.api) : L"FPS";
        AddWrapped(rows, label, th.lFps, v);
    }
    if (it.graph) {
        Row r;
        r.type = Row::Graph;
        rows.push_back(r);
    }
    const SensorData& s = g_sensorData;
    {
        std::vector<Item> v;
        if (it.gpuTemp && s.gpuTemp > 0) v.push_back({Num(s.gpuTemp), L"°C", L"000", FontKind::Value, th.value});
        if (it.gpuHotspot && s.gpuHotspot > 0) v.push_back({Num(s.gpuHotspot), L"°C hot", L"000", FontKind::Value, th.value});
        if (it.gpuLoad && s.gpuLoad >= 0) v.push_back({Num(s.gpuLoad), L"%", L"100", FontKind::Value, th.value});
        if (it.gpuPower && s.gpuPower > 0) v.push_back({Num(s.gpuPower), L"W", L"000", FontKind::Value, th.value});
        if (it.gpuClock && s.gpuClock > 0) v.push_back({Num(s.gpuClock), L"MHz", L"0000", FontKind::Value, th.value});
        AddWrapped(rows, L"GPU", th.lGpu, v);
    }
    if (it.vram && s.vramUsedMB > 0) AddWrapped(rows, L"VRAM", th.lVram, {{Num(s.vramUsedMB), L"MB", L"00000", FontKind::Value, th.value}});
    {
        std::vector<Item> v;
        if (it.cpuLoad && s.cpuLoad >= 0) v.push_back({Num(s.cpuLoad), L"%", L"100", FontKind::Value, th.value});
        if (it.cpuClock && s.cpuClock > 0) v.push_back({Num(s.cpuClock), L"MHz", L"0000", FontKind::Value, th.value});
        AddWrapped(rows, L"CPU", th.lCpu, v);
    }
    if (it.ram && s.ramUsedMB > 0) AddWrapped(rows, L"RAM", th.lRam, {{Num(s.ramUsedMB / 1024.0, 1), L"GB", L"00.0", FontKind::Value, th.value}});
    if (it.time) {
        SYSTEMTIME st;
        GetLocalTime(&st);
        wchar_t b[16];
        swprintf(b, 16, L"%02d:%02d", st.wHour, st.wMinute);
        AddWrapped(rows, T(L"TIME", L"TID"), th.lTime, {{b, L"", L"00:00", FontKind::Value, th.value}});
    }

    const ULONGLONG now = GetTickCount64();
    if (g_benchOn) {
        ULONGLONG secs = (now - g_benchStart) / 1000;
        wchar_t b[32];
        swprintf(b, 32, L"%02llu:%02llu", secs / 60, secs % 60);
        AddWrapped(rows, L"REC", 0xFF4A4A, {{b, L"", L"00:00", FontKind::Value, th.value}});
    } else if (now < g_benchResultUntil) {
        if (g_benchResult.ok) {
            AddWrapped(rows, L"BENCH", th.lFps,
                       {{Num(g_benchResult.avgFps), L"avg", L"0000", FontKind::Value, th.value},
                        {Num(g_benchResult.low1), L"1%", L"0000", FontKind::Value, th.value},
                        {Num(g_benchResult.low01), L"0.1%", L"0000", FontKind::Value, th.value}});
            Row r;
            r.type = Row::Message;
            r.msg = T(L"Saved in Documents\\Fjordpulse\\Benchmarks", L"Lagret i Dokumenter\\Fjordpulse\\Benchmarks");
            r.msgColor = th.unit;
            rows.push_back(r);
        } else {
            Row r;
            r.type = Row::Message;
            r.msg = T(L"Benchmark: no frames recorded", L"Benchmark: ingen bilder registrert");
            r.msgColor = 0xFF6060;
            rows.push_back(r);
        }
    }
    if (!g_fpsError.empty() && (it.fps || it.frametime || it.low1)) {
        Row r;
        r.type = Row::Message;
        r.msg = g_fpsError;
        r.msgColor = 0xFF6060;
        rows.push_back(r);
    }
    if (g_moveMode) {
        Row r;
        r.type = Row::Message;
        r.msg = std::wstring(T(L"Drag to move · ", L"Dra for å flytte · ")) + cfg::Widen(g_cfg.keyMove) + T(L" when done", L" når du er ferdig");
        r.msgColor = th.unit;
        rows.push_back(r);
    }
    return rows;
}

Font& FontOf(FontKind k) { return k == FontKind::Big ? g_fBig : g_fValue; }

void DrawText(Font& f, const std::wstring& s, float x, float baseline, uint32_t color, const Theme& th, float s1) {
    if (s.empty()) return;
    const float y = baseline - f.baseline;
    if (th.shadowAlpha > 0) {
        g_brush->SetColor(Col(th.shadow, th.shadowAlpha));
        float o = std::max(1.0f, std::round(s1));
        g_rt->DrawText(s.c_str(), (UINT32)s.size(), f.f, D2D1_RECT_F{x + o, y + o, x + o + 4096, y + o + 4096}, g_brush);
    }
    g_brush->SetColor(Col(color));
    g_rt->DrawText(s.c_str(), (UINT32)s.size(), f.f, D2D1_RECT_F{x, y, x + 4096, y + 4096}, g_brush);
}

void Render() {
    const cfg::Preset& p = CurrentPreset();
    const Theme& th = ThemeById(p.theme);
    HMONITOR mon = MonitorByIndex(p.monitor);
    const float s = (float)p.scale * MonitorScale(mon);
    EnsureFonts(s);
    if (!EnsureTarget()) return;

    std::vector<Row> rows = BuildRows(p, th);
    if (rows.empty()) {
        Row r;
        r.type = Row::Message;
        r.msg = T(L"Fjordpulse: no stats selected", L"Fjordpulse: ingen verdier valgt");
        r.msgColor = th.value;
        rows.push_back(r);
    }

    const float pad = 10 * s, labelGap = 14 * s, colGap = 14 * s, unitGap = 3 * s, rowGap = 2 * s;
    float labelW = 0;
    std::vector<float> colW;
    float msgW = 0;
    for (auto& r : rows) {
        if (r.type == Row::Stats) {
            labelW = std::max(labelW, Measure(g_fLabel, r.label, 0));
            for (size_t i = 0; i < r.items.size(); ++i) {
                auto& it = r.items[i];
                float w = Measure(FontOf(it.kind), it.tmpl, it.kind == FontKind::Big ? 2 : 1) +
                          (it.unit.empty() ? 0 : unitGap + Measure(g_fUnit, it.unit, 3));
                if (colW.size() <= i) colW.push_back(0);
                colW[i] = std::max(colW[i], w);
            }
        } else if (r.type == Row::Message) {
            msgW = std::max(msgW, Measure(g_fMsg, r.msg, 4));
        }
    }
    float statsW = labelW + (colW.empty() ? 0 : labelGap);
    for (size_t i = 0; i < colW.size(); ++i) statsW += colW[i] + (i + 1 < colW.size() ? colGap : 0);
    const float graphH = 34 * s;
    float contentW = std::max({statsW, msgW, 0.f});
    bool hasGraph = false;
    for (auto& r : rows) hasGraph |= r.type == Row::Graph;
    if (hasGraph) contentW = std::max(contentW, 230 * s);

    // row metrics
    struct RM { float top, baseline, height; };
    std::vector<RM> rm(rows.size());
    float y = pad;
    for (size_t i = 0; i < rows.size(); ++i) {
        auto& r = rows[i];
        float asc = 0, desc = 0;
        auto use = [&](Font& f) { asc = std::max(asc, f.baseline); desc = std::max(desc, f.height - f.baseline); };
        if (r.type == Row::Stats) {
            use(g_fLabel);
            for (auto& it : r.items) use(FontOf(it.kind));
        } else if (r.type == Row::Message) {
            use(g_fMsg);
        }
        float h = r.type == Row::Graph ? graphH + 6 * s : asc + desc;
        rm[i] = {y, y + asc, h};
        y += h + rowGap;
    }
    const int W = (int)std::ceil(contentW + pad * 2);
    const int H = (int)std::ceil(y - rowGap + pad);

    EnsureDib(W, H);
    RECT rc{0, 0, W, H};
    if (FAILED(g_rt->BindDC(g_memDC, &rc))) return;
    g_rt->BeginDraw();
    g_rt->Clear(D2D1_COLOR_F{0, 0, 0, 0});

    float bgA = p.opacity / 100.f;
    if (g_moveMode) bgA = std::max(bgA, 0.6f);
    if (bgA > 0.001f) {
        g_brush->SetColor(Col(th.bg, bgA));
        D2D1_ROUNDED_RECT rr{D2D1_RECT_F{0.5f, 0.5f, W - 0.5f, H - 0.5f}, 8 * s, 8 * s};
        g_rt->FillRoundedRectangle(rr, g_brush);
    }
    if (g_moveMode) {
        if (!g_dash) {
            D2D1_STROKE_STYLE_PROPERTIES sp{};
            sp.dashStyle = D2D1_DASH_STYLE_DASH;
            sp.dashCap = D2D1_CAP_STYLE_ROUND;
            g_d2d->CreateStrokeStyle(&sp, nullptr, 0, &g_dash);
        }
        g_brush->SetColor(Col(th.graph));
        D2D1_ROUNDED_RECT rr{D2D1_RECT_F{1.5f, 1.5f, W - 1.5f, H - 1.5f}, 8 * s, 8 * s};
        g_rt->DrawRoundedRectangle(rr, g_brush, 1.5f * s, g_dash);
    }

    for (size_t i = 0; i < rows.size(); ++i) {
        auto& r = rows[i];
        const float x0 = pad;
        if (r.type == Row::Stats) {
            DrawText(g_fLabel, r.label, x0, rm[i].baseline, r.labelColor, th, s);
            float x = x0 + labelW + labelGap;
            for (size_t c = 0; c < r.items.size(); ++c) {
                auto& it = r.items[c];
                Font& f = FontOf(it.kind);
                DrawText(f, it.value, x, rm[i].baseline, it.color, th, s);
                if (!it.unit.empty()) {
                    float vw = Measure(f, it.value);
                    DrawText(g_fUnit, it.unit, x + vw + unitGap, rm[i].baseline, th.unit, th, s);
                }
                x += colW[c] + colGap;
            }
        } else if (r.type == Row::Message) {
            DrawText(g_fMsg, r.msg, x0, rm[i].baseline, r.msgColor, th, s);
        } else if (r.type == Row::Graph) {
            const float gx = x0, gy = rm[i].top + 3 * s, gw = contentW, gh = graphH;
            g_brush->SetColor(Col(th.unit, 0.18f));
            g_rt->DrawLine(D2D1_POINT_2F{gx, gy + gh}, D2D1_POINT_2F{gx + gw, gy + gh}, g_brush, 1.0f);
            const auto& v = g_stats.recent;
            if (g_stats.active && v.size() >= 2) {
                double sum = 0, mx = 0;
                for (float f : v) { sum += f; mx = std::max(mx, (double)f); }
                double avg = sum / v.size();
                double top = std::max({avg * 2.2, mx * 1.1, 1.0});
                auto Y = [&](double ms) { return (float)(gy + gh - std::min(1.0, ms / top) * gh); };
                g_brush->SetColor(Col(th.unit, 0.30f));
                float ay = Y(avg);
                g_rt->DrawLine(D2D1_POINT_2F{gx, ay}, D2D1_POINT_2F{gx + gw, ay}, g_brush, 1.0f);
                const size_t n = v.size();
                const float step = gw / float(std::max<size_t>(1, n - 1));
                for (size_t k = 1; k < n; ++k) {
                    bool spike = v[k] > avg * 1.8 && v[k] - avg > 4.0;
                    g_brush->SetColor(Col(spike ? th.spike : th.graph));
                    g_rt->DrawLine(D2D1_POINT_2F{gx + (k - 1) * step, Y(v[k - 1])}, D2D1_POINT_2F{gx + k * step, Y(v[k])}, g_brush,
                                   1.6f * s);
                }
            }
        }
    }

    HRESULT hr = g_rt->EndDraw();
    if (hr == (HRESULT)D2DERR_RECREATE_TARGET) {
        Release(g_brush);
        Release(g_rt);
        return;
    }

    // Position from the preset's monitor + anchor + offset.
    RECT mr = MonitorRect(mon);
    const std::string& a = p.anchor;
    const int mw = mr.right - mr.left, mh = mr.bottom - mr.top;
    int px = mr.left + p.x, py = mr.top + p.y;
    if (a[1] == 'c') px = mr.left + (mw - W) / 2 + p.x;
    else if (a[1] == 'r') px = mr.right - W - p.x;
    if (a[0] == 'm') py = mr.top + (mh - H) / 2 + p.y;
    else if (a[0] == 'b') py = mr.bottom - H - p.y;

    POINT dst{px, py}, src{0, 0};
    SIZE sz{W, H};
    BLENDFUNCTION bf{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    HDC screen = GetDC(nullptr);
    UpdateLayeredWindow(g_hwnd, screen, g_dragging ? nullptr : &dst, &sz, g_memDC, &src, 0, &bf, ULW_ALPHA);
    ReleaseDC(nullptr, screen);
}

// After the user drags the overlay, store the new spot relative to the nearest anchor.
void StoreDraggedPosition() {
    cfg::Preset* p = MutableCurrentPreset();
    if (!p) return;
    RECT wr;
    GetWindowRect(g_hwnd, &wr);
    HMONITOR mon = MonitorFromRect(&wr, MONITOR_DEFAULTTONEAREST);
    RECT mr = MonitorRect(mon);
    const int w = wr.right - wr.left, h = wr.bottom - wr.top;
    const int mw = mr.right - mr.left, mh = mr.bottom - mr.top;
    const int cx = (wr.left + wr.right) / 2 - mr.left, cy = (wr.top + wr.bottom) / 2 - mr.top;
    char col = cx < mw / 3 ? 'l' : (cx > mw * 2 / 3 ? 'r' : 'c');
    char row = cy < mh / 3 ? 't' : (cy > mh * 2 / 3 ? 'b' : 'm');
    p->anchor = std::string{row, col};
    p->monitor = MonitorIndexOf(mon);
    if (col == 'l') p->x = wr.left - mr.left;
    else if (col == 'r') p->x = mr.right - wr.right;
    else p->x = wr.left - (mr.left + (mw - w) / 2);
    if (row == 't') p->y = wr.top - mr.top;
    else if (row == 'b') p->y = mr.bottom - wr.bottom;
    else p->y = wr.top - (mr.top + (mh - h) / 2);
    SaveSettings();
}

void SetMoveMode(bool on) {
    g_moveMode = on;
    LONG_PTR ex = GetWindowLongPtrW(g_hwnd, GWL_EXSTYLE);
    if (on) ex &= ~WS_EX_TRANSPARENT;
    else ex |= WS_EX_TRANSPARENT;
    SetWindowLongPtrW(g_hwnd, GWL_EXSTYLE, ex);
    UpdateTray();
}

// ------------------------------------------------------------------ benchmark
void WriteBenchmark(const BenchmarkResult& r) {
    SYSTEMTIME st;
    GetLocalTime(&st);
    wchar_t stamp[64];
    swprintf(stamp, 64, L"%04d-%02d-%02d_%02d-%02d-%02d", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    std::wstring game = g_benchGame.empty() ? L"game" : g_benchGame;
    for (auto& c : game) if (wcschr(L"\\/:*?\"<>|", c)) c = L'_';
    g_benchFile = cfg::BenchmarkDir() + L"\\" + game + L"_" + stamp + L".csv";

    std::string o;
    char b[256];
    o += "Fjordpulse benchmark\n";
    o += "Game," + cfg::Narrow(g_benchGame) + "\n";
    o += "API," + cfg::Narrow(GfxApiName(g_benchApi)) + "\n";
    snprintf(b, sizeof(b), "Date,%04d-%02d-%02d %02d:%02d:%02d\n", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond); o += b;
    snprintf(b, sizeof(b), "Duration (s),%.2f\nFrames,%zu\nAverage FPS,%.1f\n1%% low FPS,%.1f\n0.1%% low FPS,%.1f\nMin FPS,%.1f\nMax FPS,%.1f\n",
             r.seconds, r.frames, r.avgFps, r.low1, r.low01, r.minFps, r.maxFps);
    o += b;
    o += "GPU," + cfg::Narrow(g_sensorData.gpuName) + "\n\nFrame,Time (s),Frame time (ms)\n";
    double t = 0;
    for (size_t i = 0; i < r.frameTimesMs.size(); ++i) {
        t += r.frameTimesMs[i] / 1000.0;
        snprintf(b, sizeof(b), "%zu,%.4f,%.3f\n", i + 1, t, r.frameTimesMs[i]);
        o += b;
    }
    cfg::WriteFileAtomic(g_benchFile, o);
}

void ToggleBenchmark() {
    if (!g_benchOn) {
        if (!g_frames.Running() || !g_stats.active || !g_targetPid) {
            g_benchResult = BenchmarkResult{};
            g_benchResultUntil = GetTickCount64() + 4000;
            return;
        }
        g_frames.BeginCapture(g_targetPid);
        g_benchOn = true;
        g_benchStart = GetTickCount64();
        g_benchGame = g_targetName;
        g_benchApi = g_stats.api;
    } else {
        g_benchOn = false;
        g_benchResult = g_frames.EndCapture();
        if (g_benchResult.ok) WriteBenchmark(g_benchResult);
        g_benchResultUntil = GetTickCount64() + 20000;
    }
    UpdateTray();
}

// ------------------------------------------------------------------ status file for the app
void WriteStatus(bool running) {
    json j{{"running", running},
           {"pid", GetCurrentProcessId()},
           {"version", cfg::Narrow(FJORDPULSE_VERSION)},
           {"game", cfg::Narrow(g_targetName)},
           {"gameExe", cfg::Narrow(g_targetExe)},
           {"active", g_stats.active},
           {"fps", g_shown.active ? std::round(g_shown.fps) : 0},
           {"api", cfg::Narrow(GfxApiName(g_shown.api))},
           {"preset", CurrentPreset().id},
           {"gpu", cfg::Narrow(g_sensorData.gpuName)},
           {"sensors", cfg::Narrow(g_sensorData.gpuBackend)},
           {"fpsError", cfg::Narrow(g_fpsError)},
           {"moveMode", g_moveMode},
           {"benchmark", g_benchOn},
           {"autostartTask", g_taskExists},
           {"overlayW", g_dibW}, {"overlayH", g_dibH}, {"hotkeysTaken", g_hotkeysTaken},
           {"time", (long long)time(nullptr)}};
    cfg::WriteFileAtomic(cfg::StatusPath(), j.dump());
}

// ------------------------------------------------------------------ tray
enum MenuId {
    IdOpenApp = 100, IdShow, IdMove, IdBench, IdBenchFolder, IdExit, IdPresetBase = 200
};
constexpr UINT WM_TRAY = WM_APP + 1;

void UpdateTray() {
    if (!g_hwnd) return;
    if (!g_cfg.trayIcon) {
        if (g_trayAdded) { Shell_NotifyIconW(NIM_DELETE, &g_nid); g_trayAdded = false; }
        return;
    }
    g_nid.cbSize = sizeof(g_nid);
    g_nid.hWnd = g_hwnd;
    g_nid.uID = 1;
    g_nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    g_nid.uCallbackMessage = WM_TRAY;
    g_nid.hIcon = g_icon;
    std::wstring tip = L"Fjordpulse";
    if (g_benchOn) tip += T(L" – recording benchmark", L" – tar opp benchmark");
    else if (g_shown.active && !g_targetName.empty()) tip += L" – " + g_targetName + L": " + Num(g_shown.fps) + L" FPS";
    wcsncpy(g_nid.szTip, tip.c_str(), ARRAYSIZE(g_nid.szTip) - 1);
    if (!g_trayAdded) g_trayAdded = Shell_NotifyIconW(NIM_ADD, &g_nid);
    else Shell_NotifyIconW(NIM_MODIFY, &g_nid);
}

void OpenApp() {
    std::wstring self = SelfPath();
    std::wstring dir = self.substr(0, self.find_last_of(L"\\/"));
    std::wstring app = dir + L"\\Fjordpulse.exe";
    // Start it through Explorer so it runs as a normal (non-admin) app.
    ShellExecuteW(nullptr, L"open", L"explorer.exe", (L"\"" + app + L"\"").c_str(), nullptr, SW_SHOWNORMAL);
}

void ShowMenu() {
    HMENU m = CreatePopupMenu();
    HMENU pm = CreatePopupMenu();
    const std::string cur = CurrentPreset().id;
    for (size_t i = 0; i < g_cfg.presets.size(); ++i)
        AppendMenuW(pm, MF_STRING | (g_cfg.presets[i].id == g_cfg.activePreset ? MF_CHECKED : 0), IdPresetBase + i,
                    cfg::Widen(g_cfg.presets[i].name).c_str());
    AppendMenuW(m, MF_STRING, IdOpenApp, T(L"Open Fjordpulse", L"Åpne Fjordpulse"));
    SetMenuDefaultItem(m, IdOpenApp, FALSE);
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    const std::wstring kt = L"\t" + cfg::Widen(g_cfg.keyToggle), km = L"\t" + cfg::Widen(g_cfg.keyMove), kb = L"\t" + cfg::Widen(g_cfg.keyBench);
    AppendMenuW(m, MF_STRING | (g_cfg.enabled ? MF_CHECKED : 0), IdShow, (std::wstring(T(L"Show overlay", L"Vis overlay")) + kt).c_str());
    AppendMenuW(m, MF_STRING | (g_moveMode ? MF_CHECKED : 0), IdMove, (std::wstring(T(L"Move overlay", L"Flytt overlay")) + km).c_str());
    AppendMenuW(m, MF_STRING, IdBench, (std::wstring(g_benchOn ? T(L"Stop benchmark", L"Stopp benchmark") : T(L"Start benchmark", L"Start benchmark")) + kb).c_str());
    AppendMenuW(m, MF_POPUP, (UINT_PTR)pm, T(L"Preset", L"Forhåndsvalg"));
    AppendMenuW(m, MF_STRING, IdBenchFolder, T(L"Open benchmark folder", L"Åpne benchmark-mappen"));
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING, IdExit, T(L"Close overlay", L"Lukk overlay"));
    POINT pt;
    GetCursorPos(&pt);
    SetForegroundWindow(g_hwnd);
    UINT cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_NONOTIFY, pt.x, pt.y, 0, g_hwnd, nullptr);
    DestroyMenu(m);
    (void)cur;
    switch (cmd) {
    case IdOpenApp: OpenApp(); break;
    case IdShow: g_cfg.enabled = !g_cfg.enabled; SaveSettings(); break;
    case IdMove: SetMoveMode(!g_moveMode); break;
    case IdBench: ToggleBenchmark(); break;
    case IdBenchFolder: ShellExecuteW(nullptr, L"open", cfg::BenchmarkDir().c_str(), nullptr, nullptr, SW_SHOWNORMAL); break;
    case IdExit: DestroyWindow(g_hwnd); break;
    default:
        if (cmd >= IdPresetBase && cmd < IdPresetBase + g_cfg.presets.size()) {
            g_cfg.activePreset = g_cfg.presets[cmd - IdPresetBase].id;
            SaveSettings();
        }
    }
}

// ------------------------------------------------------------------ hotkeys
void RegisterHotkeys() {
    if (!g_hwnd) return;
    const std::string want = g_cfg.hotkeys ? g_cfg.keyToggle + "|" + g_cfg.keyMove + "|" + g_cfg.keyBench : "off";
    if (want == g_hotkeyState) return;
    for (int i = 1; i <= 3; ++i) UnregisterHotKey(g_hwnd, i);
    g_hotkeysTaken.clear();
    if (g_cfg.hotkeys) {
        const std::string* keys[3] = {&g_cfg.keyToggle, &g_cfg.keyMove, &g_cfg.keyBench};
        static const char* names[3] = {"toggle", "move", "bench"};
        for (int i = 0; i < 3; ++i) {
            UINT mods, vk;
            if (!cfg::ParseHotkey(*keys[i], mods, vk) || !RegisterHotKey(g_hwnd, i + 1, mods | MOD_NOREPEAT, vk))
                g_hotkeysTaken.push_back(names[i]);
        }
    }
    g_hotkeyState = want;
}

// ------------------------------------------------------------------ main loop
void Tick() {
    static unsigned n = 0;
    ++n;
    const ULONGLONG now = GetTickCount64();
    if (n % 15 == 0 && SettingsChanged()) ReloadSettings();

    UpdateTarget();
    const cfg::Preset& p = CurrentPreset();
    const bool wantGraph = p.items.graph;
    bool wantLows = now - g_lastLows >= 500;
    FrameStats fs;
    if (g_targetPid && g_frames.Running() && g_frames.Get(g_targetPid, 180, wantLows, fs)) {
        if (wantLows) g_lastLows = now;
        else { fs.low1 = g_shown.low1; fs.low01 = g_shown.low01; }
    } else {
        fs = FrameStats{};
    }
    g_stats = fs;
    if (now - g_lastShown >= 250 || fs.active != g_shown.active) {
        g_shown = fs;
        g_lastShown = now;
    }
    g_sensorData = g_sensors.Get();

    bool show = g_cfg.enabled && (!g_cfg.gamesOnly || (g_stats.active && g_targetFullscreen));
    if (g_moveMode) show = true;
    if (show != g_visible) {
        ShowWindow(g_hwnd, show ? SW_SHOWNOACTIVATE : SW_HIDE);
        g_visible = show;
    }
    // Redraw at 30 Hz with the graph, otherwise 4 Hz.
    if (show && (wantGraph || g_moveMode || n % 8 == 0)) Render();

    if (n % 30 == 0) {
        if (show) SetWindowPos(g_hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
        WriteStatus(true);
        UpdateTray();
    }
    if (n % 300 == 0) g_frames.Prune();
}

LRESULT CALLBACK WndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == cfg::CommandMessage()) {
        switch (wp) {
        case cfg::CmdReload: if (SettingsChanged() || true) ReloadSettings(); break;
        case cfg::CmdQuit: DestroyWindow(h); break;
        case cfg::CmdMoveMode: SetMoveMode(lp != 0); break;
        case cfg::CmdToggle: g_cfg.enabled = !g_cfg.enabled; SaveSettings(); break;
        }
        return 0;
    }
    if (msg == g_taskbarCreated && g_taskbarCreated) {
        g_trayAdded = false;
        UpdateTray();
        return 0;
    }
    switch (msg) {
    case WM_TIMER: Tick(); return 0;
    case WM_HOTKEY:
        if (wp == 1) { g_cfg.enabled = !g_cfg.enabled; SaveSettings(); }
        else if (wp == 2) SetMoveMode(!g_moveMode);
        else if (wp == 3) ToggleBenchmark();
        return 0;
    case WM_TRAY:
        if (LOWORD(lp) == WM_RBUTTONUP || LOWORD(lp) == WM_CONTEXTMENU) ShowMenu();
        else if (LOWORD(lp) == WM_LBUTTONUP) ShowMenu();
        else if (LOWORD(lp) == WM_LBUTTONDBLCLK) OpenApp();
        return 0;
    case WM_NCHITTEST:
        return g_moveMode ? HTCAPTION : HTTRANSPARENT;
    case WM_ENTERSIZEMOVE: g_dragging = true; return 0;
    case WM_EXITSIZEMOVE:
        g_dragging = false;
        StoreDraggedPosition();
        return 0;
    case WM_NCRBUTTONUP:
        if (g_moveMode) SetMoveMode(false);
        return 0;
    case WM_DISPLAYCHANGE:
    case WM_DPICHANGED:
        g_fontScale = -1;
        return 0;
    case WM_QUERYENDSESSION: return TRUE;
    case WM_ENDSESSION:
        if (wp) { g_frames.Stop(); WriteStatus(false); }
        return 0;
    case WM_DESTROY:
        KillTimer(h, 1);
        if (g_benchOn) ToggleBenchmark();
        if (g_trayAdded) Shell_NotifyIconW(NIM_DELETE, &g_nid);
        g_frames.Stop();
        g_sensors.Stop();
        WriteStatus(false);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

} // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR cmdLine, int) {
    g_inst = inst;
    HANDLE mutex = CreateMutexW(nullptr, TRUE, cfg::kOverlayMutex);
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        // Already running: just ask it to reload settings.
        HWND other = FindWindowW(cfg::kOverlayWindowClass, nullptr);
        if (other) PostMessageW(other, cfg::CommandMessage(), cfg::CmdReload, 0);
        return 0;
    }
    const bool autostartFlag = cmdLine && wcsstr(cmdLine, L"--autostart");
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory), nullptr, (void**)&g_d2d)) ||
        FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), (IUnknown**)&g_dw))) {
        MessageBoxW(nullptr, L"Fjordpulse could not start Direct2D.", L"Fjordpulse", MB_ICONERROR);
        return 1;
    }

    g_icon = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON),
                               GetSystemMetrics(SM_CYSMICON), 0);
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.lpszClassName = cfg::kOverlayWindowClass;
    wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(IDI_APP));
    wc.hCursor = LoadCursorW(nullptr, IDC_SIZEALL);
    RegisterClassExW(&wc);
    g_taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");

    g_hwnd = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
                             cfg::kOverlayWindowClass, L"Fjordpulse Overlay", WS_POPUP, 0, 0, 10, 10, nullptr, nullptr, inst, nullptr);
    if (!g_hwnd) return 1;
    // Let the (non-admin) Fjordpulse app send us commands.
    ChangeWindowMessageFilterEx(g_hwnd, cfg::CommandMessage(), MSGFLT_ALLOW, nullptr);
    ChangeWindowMessageFilterEx(g_hwnd, g_taskbarCreated, MSGFLT_ALLOW, nullptr);

    if (!g_frames.Start(g_fpsError)) {
        // keep running: sensors still work
    }
    g_sensors.Start(1000);

    g_taskExists = TaskExists();
    SettingsChanged();
    ReloadSettings();
    if (autostartFlag && !g_cfg.autostart) {
        // Started by the installer with "Start the overlay with Windows" ticked.
        g_cfg.autostart = true;
        ApplyAutostart(true);
        SaveSettings();
    }
    if (GetFileAttributesW(cfg::SettingsPath().c_str()) == INVALID_FILE_ATTRIBUTES) SaveSettings();
    WriteStatus(true);

    SetTimer(g_hwnd, 1, 33, nullptr);
    MSG m;
    while (GetMessageW(&m, nullptr, 0, 0) > 0) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    ReleaseMutex(mutex);
    CloseHandle(mutex);
    return 0;
}
