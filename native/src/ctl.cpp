// fjordpulse-ctl - tiny helper the Fjordpulse app uses to talk to the overlay on Windows.
// Runs as a normal (non-admin) program and prints JSON.
//   fjordpulse-ctl status | monitors | apps | start | stop | reload | move on | move off
// Copyright (c) 2026 Jonas Olsen-Sund (LastJaegerVA). MIT License.
#include "common.h"
#include "config.h"
#include <shellapi.h>
#include <io.h>
#include <fcntl.h>
#include <map>

namespace {

std::wstring ExeDir() {
    wchar_t buf[MAX_PATH];
    GetModuleFileNameW(nullptr, buf, MAX_PATH);
    std::wstring s = buf;
    return s.substr(0, s.find_last_of(L"\\/"));
}

HWND OverlayWindow() { return FindWindowW(cfg::kOverlayWindowClass, nullptr); }

bool Send(WPARAM cmd, LPARAM lp = 0) {
    HWND h = OverlayWindow();
    return h && PostMessageW(h, cfg::CommandMessage(), cmd, lp);
}

DWORD RunHidden(const std::wstring& cmdLine) {
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    std::wstring cmd = cmdLine;
    if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) return 1;
    WaitForSingleObject(pi.hProcess, 15000);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return code;
}

bool TaskExists() { return RunHidden(L"schtasks.exe /Query /TN \"" + std::wstring(cfg::kTaskName) + L"\"") == 0; }

// Starts the overlay: through the scheduled task when "Start with Windows" is on (no prompt),
// otherwise directly (Windows asks for admin rights once).
json Start() {
    if (OverlayWindow()) return json{{"ok", true}};
    if (TaskExists() && RunHidden(L"schtasks.exe /Run /TN \"" + std::wstring(cfg::kTaskName) + L"\"") == 0)
        return json{{"ok", true}};
    std::wstring exe = ExeDir() + L"\\Fjordpulse Overlay.exe";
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
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        GetMonitorInfoW(m, &mi);
        c->list->push_back(json{{"index", c->i}, {"primary", m == c->primary}, {"w", mi.rcMonitor.right - mi.rcMonitor.left},
                                {"h", mi.rcMonitor.bottom - mi.rcMonitor.top}});
        return TRUE;
    }, (LPARAM)&ctx);
    return list;
}

std::wstring Lower(std::wstring s) {
    for (auto& c : s) c = (wchar_t)towlower(c);
    return s;
}

json Apps() {
    std::map<std::wstring, std::wstring> found;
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
            static const wchar_t* skip[] = {L"explorer.exe", L"fjordpulse.exe", L"applicationframehost.exe", L"textinputhost.exe",
                                            L"systemsettings.exe", L"shellexperiencehost.exe", L"searchhost.exe"};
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

} // namespace

int wmain(int argc, wchar_t** argv) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    std::wstring cmd = argc > 1 ? argv[1] : L"status";
    std::wstring arg = argc > 2 ? argv[2] : L"";
    json out;
    if (cmd == L"status") out = json{{"running", OverlayWindow() != nullptr}, {"autostartTask", TaskExists()}};
    else if (cmd == L"monitors") out = json{{"monitors", Monitors()}};
    else if (cmd == L"apps") out = json{{"apps", Apps()}};
    else if (cmd == L"start") out = Start();
    else if (cmd == L"stop") out = json{{"ok", Send(cfg::CmdQuit)}};
    else if (cmd == L"reload") out = json{{"ok", Send(cfg::CmdReload)}};
    else if (cmd == L"move") out = json{{"ok", Send(cfg::CmdMoveMode, arg == L"on" ? 1 : 0)}};
    else out = json{{"ok", false}, {"error", "unknown command"}};
    std::string s = out.dump() + "\n";
    DWORD w;
    WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), s.data(), (DWORD)s.size(), &w, nullptr);
    return 0;
}
