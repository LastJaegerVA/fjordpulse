// Fjordpulse - frame timing via Event Tracing for Windows.
// Copyright (c) 2026 Jonas Olsen-Sund (LastJaegerVA). MIT License.
//
// Event IDs and keywords follow Intel PresentMon's provider definitions (MIT).
#include "frames.h"
#include <tlhelp32.h>
#include <cwctype>

namespace {

const wchar_t kSessionName[] = L"Fjordpulse Frame Session";

// {CA11C036-0102-4A2D-A6AD-F03CFED5D3C9}
const GUID kDxgi   = {0xCA11C036, 0x0102, 0x4A2D, {0xA6, 0xAD, 0xF0, 0x3C, 0xFE, 0xD5, 0xD3, 0xC9}};
// {783ACA0A-790E-4D7F-8451-AA850511C6B9}
const GUID kD3D9   = {0x783ACA0A, 0x790E, 0x4D7F, {0x84, 0x51, 0xAA, 0x85, 0x05, 0x11, 0xC6, 0xB9}};
// {802EC45A-1E99-4B83-9920-87C98277BA9D}
const GUID kDxgKrnl = {0x802EC45A, 0x1E99, 0x4B83, {0x99, 0x20, 0x87, 0xC9, 0x82, 0x77, 0xBA, 0x9D}};

constexpr USHORT kDxgiPresentStart = 0x2A, kDxgiPresentMpoStart = 0x37;
constexpr USHORT kD3D9PresentStart = 0x01;
constexpr USHORT kKBlitInfo = 0xA6, kKFlipInfo = 0xA8, kKHistStart = 0xAB, kKPresentInfo = 0xB8,
                 kKHistDetailedStart = 0xD7;

#ifndef EVENT_FILTER_TYPE_EVENT_ID
#define EVENT_FILTER_TYPE_EVENT_ID (0x80000200)
#endif

#pragma pack(push, 1)
struct EventIdFilter {
    BOOLEAN FilterIn;
    UCHAR Reserved;
    USHORT Count;
    USHORT Events[8];
};
#pragma pack(pop)

ULONG EnableProvider(TRACEHANDLE session, const GUID& guid, ULONGLONG anyKw, std::initializer_list<USHORT> ids) {
    EventIdFilter f{};
    f.FilterIn = TRUE;
    f.Count = 0;
    for (USHORT id : ids) f.Events[f.Count++] = id;

    EVENT_FILTER_DESCRIPTOR desc{};
    desc.Ptr = (ULONGLONG)(uintptr_t)&f;
    desc.Size = (ULONG)(offsetof(EventIdFilter, Events) + f.Count * sizeof(USHORT));
    desc.Type = EVENT_FILTER_TYPE_EVENT_ID;

    ENABLE_TRACE_PARAMETERS p{};
    p.Version = ENABLE_TRACE_PARAMETERS_VERSION_2;
    p.EnableFilterDesc = &desc;
    p.FilterDescCount = 1;

    ULONG st = EnableTraceEx2(session, &guid, EVENT_CONTROL_CODE_ENABLE_PROVIDER, TRACE_LEVEL_VERBOSE, anyKw, 0, 0, &p);
    if (st != ERROR_SUCCESS) {
        // Older systems: enable without the ID filter; the callback ignores the extra events.
        st = EnableTraceEx2(session, &guid, EVENT_CONTROL_CODE_ENABLE_PROVIDER, TRACE_LEVEL_VERBOSE, anyKw, 0, 0, nullptr);
    }
    return st;
}

void WINAPI EventCallback(PEVENT_RECORD rec) {
    if (rec && rec->UserContext) static_cast<FrameMonitor*>(rec->UserContext)->OnEvent(rec);
}

std::wstring Lower(std::wstring s) {
    for (auto& c : s) c = (wchar_t)towlower(c);
    return s;
}

double Percentile(std::vector<float> v, double p) {
    if (v.empty()) return 0;
    size_t k = (size_t)std::min<double>(v.size() - 1, std::max(0.0, p * (v.size() - 1)));
    std::nth_element(v.begin(), v.begin() + k, v.end());
    return v[k];
}

} // namespace

const wchar_t* GfxApiName(GfxApi api) {
    switch (api) {
    case GfxApi::D3D9: return L"D3D9";
    case GfxApi::D3D10: return L"D3D10";
    case GfxApi::D3D11: return L"D3D11";
    case GfxApi::D3D12: return L"D3D12";
    case GfxApi::Vulkan: return L"Vulkan";
    case GfxApi::OpenGL: return L"OpenGL";
    default: return L"FPS";
    }
}

bool FrameMonitor::Start(std::wstring& err) {
    if (running_) return true;
    LARGE_INTEGER f;
    QueryPerformanceFrequency(&f);
    freq_ = (uint64_t)f.QuadPart;

    const size_t nameBytes = sizeof(kSessionName);
    propsBuf_.assign(sizeof(EVENT_TRACE_PROPERTIES) + nameBytes + 16, 0);
    auto props = reinterpret_cast<EVENT_TRACE_PROPERTIES*>(propsBuf_.data());
    auto resetProps = [&] {
        std::fill(propsBuf_.begin(), propsBuf_.end(), 0);
        props->Wnode.BufferSize = (ULONG)propsBuf_.size();
        props->Wnode.Flags = WNODE_FLAG_TRACED_GUID;
        props->Wnode.ClientContext = 1; // QPC timestamps
        props->LogFileMode = EVENT_TRACE_REAL_TIME_MODE;
        props->BufferSize = 4;          // KB; small buffers keep latency low
        props->MinimumBuffers = 32;
        props->MaximumBuffers = 256;
        props->FlushTimer = 1;          // seconds
        props->LoggerNameOffset = sizeof(EVENT_TRACE_PROPERTIES);
    };

    // A session left behind by a crash would block us; stop it first.
    resetProps();
    ControlTraceW(0, kSessionName, props, EVENT_TRACE_CONTROL_STOP);

    resetProps();
    ULONG st = StartTraceW(&session_, kSessionName, props);
    if (st != ERROR_SUCCESS) {
        session_ = 0;
        if (st == ERROR_ACCESS_DENIED) err = L"FPS needs admin rights";
        else err = L"FPS tracing failed (" + std::to_wstring(st) + L")";
        return false;
    }

    // DXGI / D3D9: Present_Start. Keyword 0x2 = Events, bit 63 = channel.
    EnableProvider(session_, kDxgi, 0x8000000000000002ULL, {kDxgiPresentStart, kDxgiPresentMpoStart});
    EnableProvider(session_, kD3D9, 0x8000000000000002ULL, {kD3D9PresentStart});
    // DxgKrnl: Base (0x1) + Present (0x8000000, Windows 11). Performance keyword left out on purpose.
    ULONG kst = EnableProvider(session_, kDxgKrnl, 0x8000001ULL,
                               {kKPresentInfo, kKFlipInfo, kKHistDetailedStart, kKHistStart, kKBlitInfo});
    (void)kst;

    EVENT_TRACE_LOGFILEW log{};
    log.LoggerName = const_cast<LPWSTR>(kSessionName);
    log.ProcessTraceMode = PROCESS_TRACE_MODE_REAL_TIME | PROCESS_TRACE_MODE_EVENT_RECORD;
    log.EventRecordCallback = EventCallback;
    log.Context = this;
    consumer_ = OpenTraceW(&log);
    if (consumer_ == INVALID_PROCESSTRACE_HANDLE) {
        err = L"FPS tracing failed to open (" + std::to_wstring(GetLastError()) + L")";
        resetProps();
        ControlTraceW(session_, nullptr, props, EVENT_TRACE_CONTROL_STOP);
        session_ = 0;
        return false;
    }

    running_ = true;
    thread_ = std::thread([this] {
        TRACEHANDLE h = consumer_;
        ProcessTrace(&h, 1, nullptr, nullptr);
    });
    return true;
}

void FrameMonitor::Stop() {
    if (!running_ && !session_) return;
    running_ = false;
    if (session_) {
        auto props = reinterpret_cast<EVENT_TRACE_PROPERTIES*>(propsBuf_.data());
        std::fill(propsBuf_.begin(), propsBuf_.end(), 0);
        props->Wnode.BufferSize = (ULONG)propsBuf_.size();
        props->LoggerNameOffset = sizeof(EVENT_TRACE_PROPERTIES);
        ControlTraceW(session_, nullptr, props, EVENT_TRACE_CONTROL_STOP);
        session_ = 0;
    }
    if (consumer_ != INVALID_PROCESSTRACE_HANDLE) {
        CloseTrace(consumer_);
        consumer_ = INVALID_PROCESSTRACE_HANDLE;
    }
    if (thread_.joinable()) thread_.join();
}

void FrameMonitor::OnEvent(PEVENT_RECORD rec) {
    const EVENT_HEADER& h = rec->EventHeader;
    const USHORT id = h.EventDescriptor.Id;
    int src = -1;

    if (IsEqualGUID(h.ProviderId, kDxgi)) {
        if (id != kDxgiPresentStart && id != kDxgiPresentMpoStart) return;
        // Payload: pIDXGISwapChain (pointer), Flags (UINT32), SyncInterval (INT32).
        // DXGI_PRESENT_TEST (0x1) presents don't produce frames.
        const size_t ptr = (h.Flags & EVENT_HEADER_FLAG_32_BIT_HEADER) ? 4 : 8;
        if (rec->UserDataLength >= ptr + 4) {
            uint32_t flags;
            memcpy(&flags, (const uint8_t*)rec->UserData + ptr, 4);
            if (flags & 0x1) return;
        }
        src = SrcDxgi;
    } else if (IsEqualGUID(h.ProviderId, kD3D9)) {
        if (id != kD3D9PresentStart) return;
        src = SrcD3D9;
    } else if (IsEqualGUID(h.ProviderId, kDxgKrnl)) {
        switch (id) {
        case kKPresentInfo: src = SrcKPresent; break;
        case kKFlipInfo: src = SrcKFlip; break;
        case kKHistDetailedStart: src = SrcKHistDetailed; break;
        case kKHistStart: src = SrcKHist; break;
        case kKBlitInfo: src = SrcKBlit; break;
        default: return;
        }
    } else {
        return;
    }

    const DWORD pid = h.ProcessId;
    if (pid == 0 || pid == 4) return;
    const uint64_t ts = (uint64_t)h.TimeStamp.QuadPart;
    const uint64_t window = freq_ * 10;

    std::lock_guard<std::mutex> lock(mu_);
    if (ts > latest_) latest_ = ts;
    Proc& p = procs_[pid];
    auto& dq = p.ts[src];
    if (!dq.empty() && ts < dq.back()) return; // out of order; ignore
    dq.push_back(ts);
    while (!dq.empty() && dq.front() + window < ts) dq.pop_front();
    p.last = std::max(p.last, ts);

    if (capturePid_ == pid && ts >= captureStart_) capture_[src].push_back(ts);
}

int FrameMonitor::ChooseSource(const Proc& p, uint64_t now) const {
    auto countRecent = [&](int s) {
        const auto& dq = p.ts[s];
        size_t n = 0;
        for (auto it = dq.rbegin(); it != dq.rend() && *it + freq_ >= now; ++it) ++n;
        return n;
    };
    size_t dx = countRecent(SrcDxgi), d9 = countRecent(SrcD3D9);
    if (dx || d9) return dx >= d9 ? SrcDxgi : SrcD3D9;
    int best = -1;
    size_t bestN = 0;
    for (int s = SrcKPresent; s < SrcCount; ++s) {
        size_t n = countRecent(s);
        if (n > bestN) { bestN = n; best = s; }
    }
    return best;
}

GfxApi FrameMonitor::DetectApi(DWORD pid, bool dxgi, bool d3d9) {
    if (d3d9 && !dxgi) return GfxApi::D3D9;
    bool has12 = false, has11 = false, has10 = false, has9 = false, hasVk = false, hasGl = false;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid);
    if (snap == INVALID_HANDLE_VALUE) return GfxApi::Unknown;
    MODULEENTRY32W me{};
    me.dwSize = sizeof(me);
    for (BOOL ok = Module32FirstW(snap, &me); ok; ok = Module32NextW(snap, &me)) {
        std::wstring n = Lower(me.szModule);
        if (n == L"d3d12.dll") has12 = true;
        else if (n == L"d3d11.dll") has11 = true;
        else if (n == L"d3d10.dll" || n == L"d3d10_1.dll") has10 = true;
        else if (n == L"d3d9.dll") has9 = true;
        else if (n == L"vulkan-1.dll") hasVk = true;
        else if (n == L"opengl32.dll") hasGl = true;
    }
    CloseHandle(snap);
    if (hasVk && !has12) return GfxApi::Vulkan;   // also covers DXVK
    if (dxgi) {
        if (has12) return GfxApi::D3D12;
        if (has11) return GfxApi::D3D11;
        if (has10) return GfxApi::D3D10;
        return GfxApi::D3D11;
    }
    if (d3d9 || has9) return GfxApi::D3D9;
    if (hasVk) return GfxApi::Vulkan;
    if (hasGl) return GfxApi::OpenGL;
    if (has12) return GfxApi::D3D12;
    if (has11) return GfxApi::D3D11;
    return GfxApi::Unknown;
}

bool FrameMonitor::Get(DWORD pid, size_t recentCount, bool wantLows, FrameStats& out) {
    out = FrameStats{};
    std::vector<uint64_t> ts;
    int src;
    bool needApi = false;
    {
        std::lock_guard<std::mutex> lock(mu_);
        auto it = procs_.find(pid);
        if (it == procs_.end()) return false;
        Proc& p = it->second;
        // Inactive if this process hasn't presented in ~1.5 s while others have.
        if (p.last + freq_ * 3 / 2 < latest_) return false;
        // ...or hasn't presented for 3 s at all (covers a quiet system where nothing else presents).
        LARGE_INTEGER qpc;
        QueryPerformanceCounter(&qpc);
        if (p.last + freq_ * 3 < (uint64_t)qpc.QuadPart) return false;
        src = ChooseSource(p, p.last);
        if (src < 0) return false;
        ts.assign(p.ts[src].begin(), p.ts[src].end());
        out.api = p.api;
        if (p.api == GfxApi::Unknown || p.apiCheckedAt + freq_ * 5 < latest_) {
            needApi = true;
            p.apiCheckedAt = latest_;
        }
    }
    if (needApi) {
        GfxApi a = DetectApi(pid, src == SrcDxgi, src == SrcD3D9);
        std::lock_guard<std::mutex> lock(mu_);
        auto it = procs_.find(pid);
        if (it != procs_.end() && a != GfxApi::Unknown) it->second.api = a;
        out.api = a != GfxApi::Unknown ? a : out.api;
    }
    if (ts.size() < 2) return false;

    const uint64_t last = ts.back();
    size_t first = ts.size() - 1;
    while (first > 0 && ts[first - 1] + freq_ >= last) --first;
    const size_t n = ts.size() - 1 - first;
    if (n >= 1) {
        double span = double(last - ts[first]) / double(freq_);
        out.fps = span > 0 ? n / span : 0;
    } else {
        // Very low frame rate (< 1 fps): use the last interval.
        double dt = double(last - ts[ts.size() - 2]) / double(freq_);
        out.fps = dt > 0 ? 1.0 / dt : 0;
    }
    out.frameTimeMs = out.fps > 0 ? 1000.0 / out.fps : 0;
    out.active = true;

    const size_t m = std::min(recentCount, ts.size() - 1);
    out.recent.reserve(m);
    for (size_t i = ts.size() - m; i < ts.size(); ++i)
        out.recent.push_back(float(double(ts[i] - ts[i - 1]) * 1000.0 / double(freq_)));

    if (wantLows) {
        std::vector<float> all;
        all.reserve(ts.size());
        for (size_t i = 1; i < ts.size(); ++i) all.push_back(float(double(ts[i] - ts[i - 1]) * 1000.0 / double(freq_)));
        double p99 = Percentile(all, 0.99), p999 = Percentile(all, 0.999);
        out.low1 = p99 > 0 ? 1000.0 / p99 : 0;
        out.low01 = p999 > 0 ? 1000.0 / p999 : 0;
    }
    return true;
}

void FrameMonitor::Prune() {
    std::lock_guard<std::mutex> lock(mu_);
    for (auto it = procs_.begin(); it != procs_.end();) {
        if (it->second.last + freq_ * 15 < latest_ && it->first != capturePid_) it = procs_.erase(it);
        else ++it;
    }
}

void FrameMonitor::BeginCapture(DWORD pid) {
    std::lock_guard<std::mutex> lock(mu_);
    for (auto& c : capture_) c.clear();
    captureStart_ = latest_;
    capturePid_ = pid;
}

BenchmarkResult FrameMonitor::EndCapture() {
    BenchmarkResult r;
    std::vector<uint64_t> ts;
    {
        std::lock_guard<std::mutex> lock(mu_);
        capturePid_ = 0;
        int src = -1;
        if (!capture_[SrcDxgi].empty() || !capture_[SrcD3D9].empty()) {
            src = capture_[SrcDxgi].size() >= capture_[SrcD3D9].size() ? SrcDxgi : SrcD3D9;
        } else {
            size_t best = 0;
            for (int s = SrcKPresent; s < SrcCount; ++s)
                if (capture_[s].size() > best) { best = capture_[s].size(); src = s; }
        }
        if (src >= 0) ts.swap(capture_[src]);
        for (auto& c : capture_) c.clear();
    }
    if (ts.size() < 3) return r;
    r.frameTimesMs.reserve(ts.size() - 1);
    for (size_t i = 1; i < ts.size(); ++i)
        r.frameTimesMs.push_back(float(double(ts[i] - ts[i - 1]) * 1000.0 / double(freq_)));
    r.frames = r.frameTimesMs.size();
    r.seconds = double(ts.back() - ts.front()) / double(freq_);
    r.avgFps = r.seconds > 0 ? r.frames / r.seconds : 0;
    double p99 = Percentile(r.frameTimesMs, 0.99), p999 = Percentile(r.frameTimesMs, 0.999);
    r.low1 = p99 > 0 ? 1000.0 / p99 : 0;
    r.low01 = p999 > 0 ? 1000.0 / p999 : 0;
    auto mm = std::minmax_element(r.frameTimesMs.begin(), r.frameTimesMs.end());
    r.minFps = *mm.second > 0 ? 1000.0 / *mm.second : 0;
    r.maxFps = *mm.first > 0 ? 1000.0 / *mm.first : 0;
    r.ok = true;
    return r;
}
