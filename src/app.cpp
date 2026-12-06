// Fjordpulse - the settings and preset manager app.
// Serves its own UI on 127.0.0.1 (random port + random token) and shows it in a Microsoft Edge
// app window with its own profile. When the window closes, this process exits. The overlay keeps
// running on its own; this app only edits settings.json and sends commands.
// Copyright (c) 2026 Jonas Olsen-Sund (LastJaegerVA). MIT License.
#include <winsock2.h>
#include <ws2tcpip.h>
#include "common.h"
#include "config.h"
#include <shellapi.h>
#include <shlobj.h>
#include <commdlg.h>
#include <bcrypt.h>
#include <winhttp.h>
#include <map>
#include <sstream>

#include "../res/resource.h"

namespace {

std::string g_token;
int g_port = 0;
std::atomic<ULONGLONG> g_lastPing{0};
std::atomic<bool> g_quit{false};
HWND g_msgWnd = nullptr;
HANDLE g_browser = nullptr;
std::wstring g_exeDir;

std::wstring ExeDir() {
    wchar_t buf[MAX_PATH];
    GetModuleFileNameW(nullptr, buf, MAX_PATH);
    std::wstring s = buf;
    return s.substr(0, s.find_last_of(L"\\/"));
}

std::string RandomToken() {
    unsigned char b[24];
    BCryptGenRandom(nullptr, b, sizeof(b), BCRYPT_USE_SYSTEM_PREFERRED_RNG);
    static const char* hex = "0123456789abcdef";
    std::string s;
    for (unsigned char c : b) { s += hex[c >> 4]; s += hex[c & 15]; }
    return s;
}

std::string Resource(int id) {
    HRSRC r = FindResourceW(nullptr, MAKEINTRESOURCEW(id), (LPCWSTR)RT_RCDATA);
    if (!r) return {};
    HGLOBAL g = LoadResource(nullptr, r);
    DWORD n = SizeofResource(nullptr, r);
    const char* p = (const char*)LockResource(g);
    return p ? std::string(p, n) : std::string();
}

HWND OverlayWindow() { return FindWindowW(cfg::kOverlayWindowClass, nullptr); }

void SendOverlay(WPARAM cmd, LPARAM lp = 0) {
    if (HWND h = OverlayWindow()) PostMessageW(h, cfg::CommandMessage(), cmd, lp);
}

bool TaskExists() {
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    std::wstring cmd = L"schtasks.exe /Query /TN \"" + std::wstring(cfg::kTaskName) + L"\"";
    if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) return false;
    WaitForSingleObject(pi.hProcess, 10000);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return code == 0;
}

// Starts the overlay. Through the scheduled task (no prompt) when "Start with Windows" is on,
// otherwise directly (Windows asks once for admin rights).
json StartOverlay() {
    if (OverlayWindow()) return json{{"ok", true}};
    if (TaskExists()) {
        STARTUPINFOW si{};
        si.cb = sizeof(si);
        PROCESS_INFORMATION pi{};
        std::wstring cmd = L"schtasks.exe /Run /TN \"" + std::wstring(cfg::kTaskName) + L"\"";
        if (CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
            WaitForSingleObject(pi.hProcess, 10000);
            DWORD code = 1;
            GetExitCodeProcess(pi.hProcess, &code);
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
            if (code == 0) return json{{"ok", true}};
        }
    }
    std::wstring exe = g_exeDir + L"\\Fjordpulse Overlay.exe";
    SHELLEXECUTEINFOW sei{};
    sei.cbSize = sizeof(sei);
    sei.lpVerb = L"open";
    sei.lpFile = exe.c_str();
    sei.nShow = SW_SHOWNORMAL;
    if (ShellExecuteExW(&sei)) return json{{"ok", true}};
    DWORD e = GetLastError();
    return json{{"ok", false}, {"cancelled", e == ERROR_CANCELLED}};
}

json Monitors() {
    json list = json::array();
    HMONITOR primary = MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO pmi{};
    pmi.cbSize = sizeof(pmi);
    GetMonitorInfoW(primary, &pmi);
    list.push_back(json{{"index", 0}, {"primary", true}, {"w", pmi.rcMonitor.right - pmi.rcMonitor.left},
                        {"h", pmi.rcMonitor.bottom - pmi.rcMonitor.top}});
    struct Ctx { json* list; HMONITOR primary; int i; } ctx{&list, primary, 0};
    EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR m, HDC, LPRECT, LPARAM lp) -> BOOL {
        auto c = reinterpret_cast<Ctx*>(lp);
        ++c->i;
        MONITORINFOEXW mi{};
        mi.cbSize = sizeof(mi);
        GetMonitorInfoW(m, &mi);
        c->list->push_back(json{{"index", c->i}, {"primary", m == c->primary}, {"w", mi.rcMonitor.right - mi.rcMonitor.left},
                                {"h", mi.rcMonitor.bottom - mi.rcMonitor.top}});
        return TRUE;
    }, (LPARAM)&ctx);
    return list;
}

json Status() {
    std::string text;
    json s = json::object();
    if (cfg::ReadFile(cfg::StatusPath(), text)) {
        json j = json::parse(text, nullptr, false);
        if (!j.is_discarded()) s = j;
    }
    s["running"] = OverlayWindow() != nullptr;
    return s;
}

std::wstring Lower(std::wstring s) {
    for (auto& c : s) c = (wchar_t)towlower(c);
    return s;
}

json RunningApps() {
    std::map<std::wstring, std::wstring> found; // exe -> title
    EnumWindows([](HWND w, LPARAM lp) -> BOOL {
        auto f = reinterpret_cast<std::map<std::wstring, std::wstring>*>(lp);
        if (!IsWindowVisible(w) || GetWindow(w, GW_OWNER)) return TRUE;
        if (GetWindowLongPtrW(w, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) return TRUE;
        wchar_t title[256];
        if (GetWindowTextW(w, title, 256) <= 0) return TRUE;
        DWORD pid = 0;
        GetWindowThreadProcessId(w, &pid);
        HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (!h) return TRUE;
        wchar_t path[MAX_PATH];
        DWORD n = MAX_PATH;
        if (QueryFullProcessImageNameW(h, 0, path, &n)) {
            std::wstring p = path;
            std::wstring exe = Lower(p.substr(p.find_last_of(L"\\/") + 1));
            static const wchar_t* skip[] = {L"explorer.exe", L"msedge.exe", L"fjordpulse.exe", L"applicationframehost.exe",
                                            L"textinputhost.exe", L"systemsettings.exe", L"shellexperiencehost.exe"};
            bool ok = true;
            for (auto s : skip) ok &= exe != s;
            if (ok && !f->count(exe)) (*f)[exe] = title;
        }
        CloseHandle(h);
        return TRUE;
    }, (LPARAM)&found);
    json list = json::array();
    for (auto& kv : found) list.push_back(json{{"exe", cfg::Narrow(kv.first)}, {"title", cfg::Narrow(kv.second)}});
    return list;
}

json PickExe() {
    wchar_t file[MAX_PATH] = L"";
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = GetForegroundWindow();
    ofn.lpstrFilter = L"Games (*.exe)\0*.exe\0";
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (!GetOpenFileNameW(&ofn)) return json{{"ok", false}};
    std::wstring p = file;
    return json{{"ok", true}, {"exe", cfg::Narrow(Lower(p.substr(p.find_last_of(L"\\/") + 1)))}};
}

json Benchmarks() {
    json list = json::array();
    std::wstring dir = cfg::BenchmarkDir();
    WIN32_FIND_DATAW fd;
    HANDLE f = FindFirstFileW((dir + L"\\*.csv").c_str(), &fd);
    if (f == INVALID_HANDLE_VALUE) return list;
    do {
        std::string text;
        if (!cfg::ReadFile(dir + L"\\" + fd.cFileName, text)) continue;
        json row{{"file", cfg::Narrow(fd.cFileName)}};
        std::istringstream in(text.substr(0, 4096));
        std::string line;
        int n = 0;
        while (std::getline(in, line) && n++ < 16) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            size_t c = line.find(',');
            if (c == std::string::npos) continue;
            std::string k = line.substr(0, c), v = line.substr(c + 1);
            if (k == "Game") row["game"] = v;
            else if (k == "API") row["api"] = v;
            else if (k == "Date") row["date"] = v;
            else if (k == "Duration (s)") row["seconds"] = atof(v.c_str());
            else if (k == "Average FPS") row["avg"] = atof(v.c_str());
            else if (k == "1% low FPS") row["low1"] = atof(v.c_str());
            else if (k == "0.1% low FPS") row["low01"] = atof(v.c_str());
            else if (k == "GPU") row["gpu"] = v;
        }
        list.push_back(row);
    } while (FindNextFileW(f, &fd));
    FindClose(f);
    return list;
}

bool SafeFileName(const std::wstring& n) {
    return !n.empty() && n.find_first_of(L"\\/:*?\"<>|") == std::wstring::npos && n != L"." && n != L"..";
}

// Checks GitHub for a newer release. Returns {latest, url} or {}.
json CheckUpdate() {
    json out = json::object();
    HINTERNET s = WinHttpOpen(L"Fjordpulse/" FJORDPULSE_VERSION, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0);
    if (!s) return out;
    HINTERNET c = WinHttpConnect(s, L"api.github.com", INTERNET_DEFAULT_HTTPS_PORT, 0);
    HINTERNET r = c ? WinHttpOpenRequest(c, L"GET", L"/repos/LastJaegerVA/fjordpulse/releases/latest", nullptr, nullptr, nullptr,
                                         WINHTTP_FLAG_SECURE)
                    : nullptr;
    std::string body;
    if (r && WinHttpSendRequest(r, L"Accept: application/vnd.github+json\r\n", (DWORD)-1L, nullptr, 0, 0, 0) &&
        WinHttpReceiveResponse(r, nullptr)) {
        DWORD code = 0, sz = sizeof(code);
        WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &code, &sz, nullptr);
        if (code == 200) {
            DWORD avail = 0;
            while (WinHttpQueryDataAvailable(r, &avail) && avail && body.size() < 2 * 1024 * 1024) {
                std::string chunk(avail, '\0');
                DWORD got = 0;
                if (!WinHttpReadData(r, chunk.data(), avail, &got) || !got) break;
                body.append(chunk, 0, got);
            }
        }
    }
    if (r) WinHttpCloseHandle(r);
    if (c) WinHttpCloseHandle(c);
    WinHttpCloseHandle(s);
    json j = json::parse(body, nullptr, false);
    if (!j.is_discarded() && j.is_object() && j.contains("tag_name")) {
        out["latest"] = j["tag_name"];
        out["url"] = j.value("html_url", "https://github.com/LastJaegerVA/fjordpulse/releases/latest");
    }
    return out;
}

// ------------------------------------------------------------------ HTTP
struct Request {
    std::string method, path, query, body;
    std::map<std::string, std::string> headers;
};

std::string LowerA(std::string s) {
    for (auto& c : s) c = (char)tolower((unsigned char)c);
    return s;
}

bool ReadRequest(SOCKET s, Request& req) {
    std::string buf;
    char tmp[8192];
    size_t headerEnd = std::string::npos;
    while (headerEnd == std::string::npos) {
        int n = recv(s, tmp, sizeof(tmp), 0);
        if (n <= 0) return false;
        buf.append(tmp, n);
        headerEnd = buf.find("\r\n\r\n");
        if (buf.size() > 64 * 1024 && headerEnd == std::string::npos) return false;
    }
    std::istringstream hs(buf.substr(0, headerEnd));
    std::string line;
    std::getline(hs, line);
    {
        std::istringstream rl(line);
        std::string target;
        rl >> req.method >> target;
        size_t q = target.find('?');
        req.path = target.substr(0, q);
        if (q != std::string::npos) req.query = target.substr(q + 1);
    }
    while (std::getline(hs, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        size_t c = line.find(':');
        if (c == std::string::npos) continue;
        std::string k = LowerA(line.substr(0, c)), v = line.substr(c + 1);
        while (!v.empty() && v.front() == ' ') v.erase(0, 1);
        req.headers[k] = v;
    }
    size_t len = req.headers.count("content-length") ? (size_t)strtoul(req.headers["content-length"].c_str(), nullptr, 10) : 0;
    if (len > 4 * 1024 * 1024) return false;
    req.body = buf.substr(headerEnd + 4);
    while (req.body.size() < len) {
        int n = recv(s, tmp, sizeof(tmp), 0);
        if (n <= 0) return false;
        req.body.append(tmp, n);
    }
    req.body.resize(std::min(req.body.size(), len));
    return true;
}

void Send(SOCKET s, int code, const char* type, const std::string& body) {
    const char* text = code == 200 ? "OK" : code == 403 ? "Forbidden" : code == 404 ? "Not Found" : "Bad Request";
    std::string h = "HTTP/1.1 " + std::to_string(code) + " " + text + "\r\nContent-Type: " + type +
                    "\r\nContent-Length: " + std::to_string(body.size()) +
                    "\r\nCache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\nConnection: close\r\n\r\n";
    send(s, h.data(), (int)h.size(), 0);
    send(s, body.data(), (int)body.size(), 0);
}

void SendJson(SOCKET s, const json& j) { Send(s, 200, "application/json; charset=utf-8", j.dump()); }

void Handle(SOCKET s) {
    Request req;
    if (!ReadRequest(s, req)) return;
    // Only answer requests addressed to us (blocks DNS-rebinding tricks from websites).
    std::string host = req.headers["host"];
    if (host != "127.0.0.1:" + std::to_string(g_port)) { Send(s, 403, "text/plain", "forbidden"); return; }

    if (req.method == "GET" && req.path == "/") {
        Send(s, 200, "text/html; charset=utf-8", Resource(IDR_HTML));
        return;
    }
    if (req.method == "GET" && req.path == "/icon.png") {
        Send(s, 200, "image/png", Resource(IDR_ICONPNG));
        return;
    }
    if (req.path.rfind("/api/", 0) != 0) { Send(s, 404, "text/plain", "not found"); return; }
    if (req.headers["x-fjordpulse-token"] != g_token) { Send(s, 403, "text/plain", "forbidden"); return; }
    g_lastPing = GetTickCount64();

    json body = req.body.empty() ? json::object() : json::parse(req.body, nullptr, false);
    if (body.is_discarded()) body = json::object();
    const std::string& p = req.path;

    if (p == "/api/state") {
        SendJson(s, json{{"config", cfg::ToJson(cfg::Load())}, {"status", Status()}, {"monitors", Monitors()},
                         {"version", cfg::Narrow(FJORDPULSE_VERSION)}, {"benchDir", cfg::Narrow(cfg::BenchmarkDir())}});
    } else if (p == "/api/status") {
        SendJson(s, json{{"status", Status()}});
    } else if (p == "/api/config" && req.method == "POST") {
        static std::mutex saveMu;
        std::lock_guard<std::mutex> lock(saveMu);
        bool ok = cfg::Save(cfg::FromJson(body));
        SendOverlay(cfg::CmdReload);
        SendJson(s, json{{"ok", ok}});
    } else if (p == "/api/overlay/start") {
        SendJson(s, StartOverlay());
    } else if (p == "/api/overlay/stop") {
        SendOverlay(cfg::CmdQuit);
        SendJson(s, json{{"ok", true}});
    } else if (p == "/api/overlay/move") {
        SendOverlay(cfg::CmdMoveMode, body.value("on", false) ? 1 : 0);
        SendJson(s, json{{"ok", true}});
    } else if (p == "/api/apps") {
        SendJson(s, json{{"apps", RunningApps()}});
    } else if (p == "/api/pickexe") {
        SendJson(s, PickExe());
    } else if (p == "/api/benchmarks") {
        SendJson(s, json{{"items", Benchmarks()}});
    } else if (p == "/api/open") {
        std::string what = body.value("what", "");
        if (what == "benchmarks") {
            ShellExecuteW(nullptr, L"open", cfg::BenchmarkDir().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        } else if (what == "benchmark") {
            std::wstring n = cfg::Widen(body.value("file", ""));
            if (SafeFileName(n)) {
                std::wstring path = cfg::BenchmarkDir() + L"\\" + n;
                std::wstring args = L"/select,\"" + path + L"\"";
                ShellExecuteW(nullptr, L"open", L"explorer.exe", args.c_str(), nullptr, SW_SHOWNORMAL);
            }
        } else if (what == "releases" || what == "github") {
            ShellExecuteW(nullptr, L"open", what == "releases" ? L"https://github.com/LastJaegerVA/fjordpulse/releases/latest"
                                                               : L"https://github.com/LastJaegerVA/fjordpulse",
                          nullptr, nullptr, SW_SHOWNORMAL);
        }
        SendJson(s, json{{"ok", true}});
    } else if (p == "/api/benchmark/delete") {
        std::wstring n = cfg::Widen(body.value("file", ""));
        bool ok = SafeFileName(n) && DeleteFileW((cfg::BenchmarkDir() + L"\\" + n).c_str());
        SendJson(s, json{{"ok", ok}});
    } else if (p == "/api/update") {
        SendJson(s, CheckUpdate());
    } else if (p == "/api/ping") {
        SendJson(s, json{{"ok", true}});
    } else {
        Send(s, 404, "text/plain", "not found");
    }
}

SOCKET g_listen = INVALID_SOCKET;

bool StartServer() {
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return false;
    g_listen = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (g_listen == INVALID_SOCKET) return false;
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    a.sin_port = 0;
    BOOL excl = TRUE;
    setsockopt(g_listen, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (const char*)&excl, sizeof(excl));
    if (bind(g_listen, (sockaddr*)&a, sizeof(a)) != 0 || listen(g_listen, 16) != 0) return false;
    int len = sizeof(a);
    getsockname(g_listen, (sockaddr*)&a, &len);
    g_port = ntohs(a.sin_port);
    std::thread([] {
        CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        while (!g_quit) {
            SOCKET c = accept(g_listen, nullptr, nullptr);
            if (c == INVALID_SOCKET) break;
            DWORD to = 10000;
            setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, (const char*)&to, sizeof(to));
            // Slow calls (file picker, update check) get their own thread so the UI stays responsive.
            std::thread([c] {
                CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
                Handle(c);
                shutdown(c, SD_BOTH);
                closesocket(c);
                CoUninitialize();
            }).detach();
        }
    }).detach();
    return true;
}

// ------------------------------------------------------------------ window (Edge app mode)
std::wstring FindEdge() {
    const wchar_t* key = L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\App Paths\\msedge.exe";
    for (HKEY root : {HKEY_LOCAL_MACHINE, HKEY_CURRENT_USER}) {
        wchar_t buf[MAX_PATH];
        DWORD sz = sizeof(buf);
        if (RegGetValueW(root, key, nullptr, RRF_RT_REG_SZ, nullptr, buf, &sz) == ERROR_SUCCESS &&
            GetFileAttributesW(buf) != INVALID_FILE_ATTRIBUTES)
            return buf;
    }
    for (const wchar_t* env : {L"ProgramFiles(x86)", L"ProgramFiles", L"LOCALAPPDATA"}) {
        wchar_t base[MAX_PATH];
        if (!GetEnvironmentVariableW(env, base, MAX_PATH)) continue;
        std::wstring p = std::wstring(base) + L"\\Microsoft\\Edge\\Application\\msedge.exe";
        if (GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES) return p;
    }
    return {};
}

std::wstring Url() { return L"http://127.0.0.1:" + std::to_wstring(g_port) + L"/#t=" + cfg::Widen(g_token); }

void OpenWindow() {
    std::wstring edge = FindEdge();
    if (!edge.empty()) {
        PWSTR la = nullptr;
        std::wstring profile;
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &la)) && la) profile = std::wstring(la) + L"\\Fjordpulse\\AppWindow";
        if (la) CoTaskMemFree(la);
        std::wstring cmd = L"\"" + edge + L"\" --app=\"" + Url() + L"\" --user-data-dir=\"" + profile +
                           L"\" --window-size=1180,780 --no-first-run --no-default-browser-check --disable-sync"
                           L" --disable-features=Translate,msEdgeSidebarV2,msUndersideButton";
        STARTUPINFOW si{};
        si.cb = sizeof(si);
        PROCESS_INFORMATION pi{};
        if (CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
            CloseHandle(pi.hThread);
            if (g_browser) CloseHandle(g_browser);
            g_browser = pi.hProcess;
            return;
        }
    }
    ShellExecuteW(nullptr, L"open", Url().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

UINT g_showMsg = 0;

LRESULT CALLBACK MsgProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    if (m == g_showMsg) { OpenWindow(); return 0; }
    return DefWindowProcW(h, m, wp, lp);
}

} // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    g_showMsg = RegisterWindowMessageW(L"Fjordpulse.App.Show.v1");
    HANDLE mutex = CreateMutexW(nullptr, TRUE, cfg::kSettingsMutex);
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        if (HWND other = FindWindowW(L"FjordpulseAppHost", nullptr)) PostMessageW(other, g_showMsg, 0, 0);
        return 0;
    }
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    g_exeDir = ExeDir();
    g_token = RandomToken();

    WNDCLASSW wc{};
    wc.lpfnWndProc = MsgProc;
    wc.hInstance = inst;
    wc.lpszClassName = L"FjordpulseAppHost";
    RegisterClassW(&wc);
    g_msgWnd = CreateWindowW(L"FjordpulseAppHost", L"Fjordpulse", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, inst, nullptr);

    if (!StartServer()) {
        MessageBoxW(nullptr, L"Fjordpulse could not start its window.", L"Fjordpulse", MB_ICONERROR);
        return 1;
    }
    // Save defaults on first run so the overlay and the app agree.
    if (GetFileAttributesW(cfg::SettingsPath().c_str()) == INVALID_FILE_ATTRIBUTES) cfg::Save(cfg::Defaults());

    g_lastPing = GetTickCount64();
    OpenWindow();

    // Stay alive while the window is open: the Edge process with our own profile lives exactly as
    // long as the window. As a fallback (normal browser tab) we exit when the page stops polling.
    MSG m;
    while (!g_quit) {
        DWORD n = g_browser ? 1 : 0;
        DWORD r = MsgWaitForMultipleObjects(n, &g_browser, FALSE, 1000, QS_ALLINPUT);
        if (n && r == WAIT_OBJECT_0) {
            CloseHandle(g_browser);
            g_browser = nullptr;
            // Edge may hand the window to an already running process of the same profile;
            // the page heartbeat decides from here.
        }
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
        if (!g_browser && GetTickCount64() - g_lastPing > 12000) g_quit = true;
    }
    closesocket(g_listen);
    WSACleanup();
    ReleaseMutex(mutex);
    CloseHandle(mutex);
    return 0;
}
