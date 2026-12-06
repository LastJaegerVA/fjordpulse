// Fjordpulse - frame timing via Event Tracing for Windows (no injection into games).
// Copyright (c) 2026 Jonas Olsen-Sund (LastJaegerVA). MIT License.
#pragma once
#include "common.h"

enum class GfxApi { Unknown, D3D9, D3D10, D3D11, D3D12, Vulkan, OpenGL };
const wchar_t* GfxApiName(GfxApi api);

struct FrameStats {
    bool   active = false;      // the process presented frames during the last second
    double fps = 0;             // average over the last second
    double frameTimeMs = 0;     // average frame time over the last second
    double low1 = 0;            // 1% low FPS over the last 10 seconds (99th percentile frame time)
    double low01 = 0;           // 0.1% low FPS over the last 10 seconds
    GfxApi api = GfxApi::Unknown;
    std::vector<float> recent;  // most recent frame times in ms, oldest first
};

struct BenchmarkResult {
    bool ok = false;
    double seconds = 0, avgFps = 0, low1 = 0, low01 = 0, minFps = 0, maxFps = 0;
    size_t frames = 0;
    std::vector<float> frameTimesMs;
};

class FrameMonitor {
public:
    ~FrameMonitor() { Stop(); }
    // Starts the real-time trace session. Returns false and sets err on failure.
    bool Start(std::wstring& err);
    void Stop();
    bool Running() const { return running_; }

    // Stats for one process. recentCount = how many recent frame times to return for the graph.
    bool Get(DWORD pid, size_t recentCount, bool wantLows, FrameStats& out);
    // Drop processes that stopped presenting a while ago.
    void Prune();

    void BeginCapture(DWORD pid);
    BenchmarkResult EndCapture();
    bool Capturing() const { return capturePid_ != 0; }

    // Called from the ETW callback.
    void OnEvent(PEVENT_RECORD rec);

private:
    // Sources of present events. Runtime events (DXGI / D3D9) are preferred because they map 1:1 to
    // frames. For Vulkan, OpenGL and anything else we fall back to whichever kernel event type is
    // most frequent for that process (each type fires at most once per present).
    enum Src { SrcDxgi, SrcD3D9, SrcKPresent, SrcKFlip, SrcKHistDetailed, SrcKHist, SrcKBlit, SrcCount };
    struct Proc {
        std::deque<uint64_t> ts[SrcCount];
        uint64_t last = 0;
        GfxApi api = GfxApi::Unknown;
        uint64_t apiCheckedAt = 0;
    };
    int ChooseSource(const Proc& p, uint64_t now) const;
    GfxApi DetectApi(DWORD pid, bool dxgi, bool d3d9);

    std::mutex mu_;
    std::unordered_map<DWORD, Proc> procs_;
    uint64_t latest_ = 0;   // newest event timestamp seen (QPC)
    uint64_t freq_ = 1;

    std::atomic<DWORD> capturePid_{0};
    std::vector<uint64_t> capture_[SrcCount];
    uint64_t captureStart_ = 0;

    TRACEHANDLE session_ = 0;
    TRACEHANDLE consumer_ = INVALID_PROCESSTRACE_HANDLE;
    std::thread thread_;
    std::atomic<bool> running_{false};
    std::vector<uint8_t> propsBuf_;
};
