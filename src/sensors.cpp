// Fjordpulse - hardware sensors.
// Copyright (c) 2026 Jonas Olsen-Sund (LastJaegerVA). MIT License.
#include "sensors.h"
#include <pdh.h>
#include <pdhmsg.h>
#include <condition_variable>
#include <map>
#include "../third_party/adl/adl_sdk.h"

namespace {

// ---------------------------------------------------------------- AMD (ADL)
void* __stdcall AdlAlloc(int size) { return malloc(size); }

struct Adl {
    typedef int (*MainCreate)(ADL_MAIN_MALLOC_CALLBACK, int, ADL_CONTEXT_HANDLE*);
    typedef int (*MainDestroy)(ADL_CONTEXT_HANDLE);
    typedef int (*NumAdapters)(ADL_CONTEXT_HANDLE, int*);
    typedef int (*AdapterInfoGet)(ADL_CONTEXT_HANDLE, LPAdapterInfo, int);
    typedef int (*ActiveGet)(ADL_CONTEXT_HANDLE, int, int*);
    typedef int (*PmLogGet)(ADL_CONTEXT_HANDLE, int, ADLPMLogDataOutput*);
    typedef int (*VramUsageGet)(ADL_CONTEXT_HANDLE, int, int*);
    typedef int (*MemInfoGet)(ADL_CONTEXT_HANDLE, int, ADLMemoryInfo2*);

    HMODULE dll = nullptr;
    ADL_CONTEXT_HANDLE ctx = nullptr;
    MainDestroy destroy = nullptr;
    PmLogGet pmlog = nullptr;
    VramUsageGet vramUsage = nullptr;
    int adapter = -1;
    double vramTotal = -1;
    std::wstring name;

    bool Init() {
        dll = LoadLibraryW(L"atiadlxx.dll");
        if (!dll) dll = LoadLibraryW(L"atiadlxy.dll");
        if (!dll) return false;
        auto create = (MainCreate)GetProcAddress(dll, "ADL2_Main_Control_Create");
        destroy = (MainDestroy)GetProcAddress(dll, "ADL2_Main_Control_Destroy");
        auto num = (NumAdapters)GetProcAddress(dll, "ADL2_Adapter_NumberOfAdapters_Get");
        auto info = (AdapterInfoGet)GetProcAddress(dll, "ADL2_Adapter_AdapterInfo_Get");
        auto active = (ActiveGet)GetProcAddress(dll, "ADL2_Adapter_Active_Get");
        pmlog = (PmLogGet)GetProcAddress(dll, "ADL2_New_QueryPMLogData_Get");
        vramUsage = (VramUsageGet)GetProcAddress(dll, "ADL2_Adapter_DedicatedVRAMUsage_Get");
        auto meminfo = (MemInfoGet)GetProcAddress(dll, "ADL2_Adapter_MemoryInfo2_Get");
        if (!create || !num || !info || !pmlog) return Fail();
        if (create(AdlAlloc, 1, &ctx) != ADL_OK) { ctx = nullptr; return Fail(); }

        int count = 0;
        if (num(ctx, &count) != ADL_OK || count <= 0) return Fail();
        std::vector<AdapterInfo> list(count);
        for (auto& a : list) { memset(&a, 0, sizeof(a)); a.iSize = sizeof(AdapterInfo); }
        if (info(ctx, list.data(), (int)(sizeof(AdapterInfo) * count)) != ADL_OK) return Fail();

        // Pick the best active AMD adapter. Discrete cards (RX / PRO / W names) win over the
        // integrated "Radeon(TM) Graphics" on Ryzen CPUs; ties go to more working sensors.
        int bestScore = -1, lastBus = -2;
        for (auto& a : list) {
            if (a.iVendorID != 1002 || a.iBusNumber < 0 || a.iBusNumber == lastBus) continue;
            int on = 1;
            if (active && active(ctx, a.iAdapterIndex, &on) == ADL_OK && !on) continue;
            ADLPMLogDataOutput out{};
            out.size = sizeof(out);
            if (pmlog(ctx, a.iAdapterIndex, &out) != ADL_OK) continue;
            lastBus = a.iBusNumber;
            int score = 0;
            for (auto& s : out.sensors) score += s.supported ? 1 : 0;
            std::string n = a.strAdapterName;
            if (n.find(" RX ") != std::string::npos || n.find("PRO") != std::string::npos ||
                n.find("Radeon VII") != std::string::npos || n.find(" W") != std::string::npos)
                score += 1000;
            if (score > bestScore) {
                bestScore = score;
                adapter = a.iAdapterIndex;
                name.assign(n.begin(), n.end());
                if (meminfo) {
                    ADLMemoryInfo2 mi{};
                    if (meminfo(ctx, a.iAdapterIndex, &mi) == ADL_OK && mi.iMemorySize > 0)
                        vramTotal = double(mi.iMemorySize) / (1024.0 * 1024.0);
                }
            }
        }
        if (adapter < 0) return Fail();
        while (!name.empty() && name.back() == L' ') name.pop_back();
        return true;
    }

    bool Fail() {
        Shutdown();
        return false;
    }

    void Shutdown() {
        if (ctx && destroy) destroy(ctx);
        ctx = nullptr;
        if (dll) FreeLibrary(dll);
        dll = nullptr;
        adapter = -1;
    }

    void Read(SensorData& d) {
        if (adapter < 0) return;
        ADLPMLogDataOutput out{};
        out.size = sizeof(out);
        if (pmlog(ctx, adapter, &out) != ADL_OK) return;
        auto get = [&](int i) -> double { return out.sensors[i].supported ? double(out.sensors[i].value) : -1.0; };
        d.gpuTemp = get(PMLOG_TEMPERATURE_EDGE);
        if (d.gpuTemp <= 0) d.gpuTemp = get(PMLOG_TEMPERATURE_GFX);
        d.gpuHotspot = get(PMLOG_TEMPERATURE_HOTSPOT);
        d.gpuLoad = get(PMLOG_INFO_ACTIVITY_GFX);
        d.gpuPower = get(PMLOG_BOARD_POWER);
        if (d.gpuPower <= 0) d.gpuPower = get(PMLOG_ASIC_POWER);
        d.gpuClock = get(PMLOG_CLK_GFXCLK);
        d.gpuMemClock = get(PMLOG_CLK_MEMCLK);
        d.gpuFan = get(PMLOG_FAN_RPM);
        if (vramUsage) {
            int mb = 0;
            if (vramUsage(ctx, adapter, &mb) == ADL_OK && mb > 0) d.vramUsedMB = mb;
        }
        if (vramTotal > 0) d.vramTotalMB = vramTotal;
        d.gpuName = name;
        d.gpuBackend = L"AMD ADL";
    }
};

// ---------------------------------------------------------------- NVIDIA (NVML)
struct Nvml {
    typedef int (*FnInit)();
    typedef int (*FnShutdown)();
    typedef int (*FnCount)(unsigned*);
    typedef int (*FnHandle)(unsigned, void**);
    typedef int (*FnTemp)(void*, int, unsigned*);
    typedef int (*FnPower)(void*, unsigned*);
    struct Util { unsigned gpu, memory; };
    typedef int (*FnUtil)(void*, Util*);
    typedef int (*FnClock)(void*, int, unsigned*);
    struct Mem { unsigned long long total, free, used; };
    typedef int (*FnMem)(void*, Mem*);
    typedef int (*FnName)(void*, char*, unsigned);
    typedef int (*FnFan)(void*, unsigned*);

    HMODULE dll = nullptr;
    void* dev = nullptr;
    FnShutdown shutdown = nullptr;
    FnTemp temp = nullptr; FnPower power = nullptr; FnUtil util = nullptr; FnClock clock = nullptr;
    FnMem mem = nullptr; FnFan fan = nullptr;
    std::wstring name;

    bool Init() {
        dll = LoadLibraryW(L"nvml.dll");
        if (!dll) {
            wchar_t pf[MAX_PATH];
            if (GetEnvironmentVariableW(L"ProgramW6432", pf, MAX_PATH)) {
                std::wstring p = std::wstring(pf) + L"\\NVIDIA Corporation\\NVSMI\\nvml.dll";
                dll = LoadLibraryW(p.c_str());
            }
        }
        if (!dll) return false;
        auto init = (FnInit)GetProcAddress(dll, "nvmlInit_v2");
        shutdown = (FnShutdown)GetProcAddress(dll, "nvmlShutdown");
        auto count = (FnCount)GetProcAddress(dll, "nvmlDeviceGetCount_v2");
        auto handle = (FnHandle)GetProcAddress(dll, "nvmlDeviceGetHandleByIndex_v2");
        temp = (FnTemp)GetProcAddress(dll, "nvmlDeviceGetTemperature");
        power = (FnPower)GetProcAddress(dll, "nvmlDeviceGetPowerUsage");
        util = (FnUtil)GetProcAddress(dll, "nvmlDeviceGetUtilizationRates");
        clock = (FnClock)GetProcAddress(dll, "nvmlDeviceGetClockInfo");
        mem = (FnMem)GetProcAddress(dll, "nvmlDeviceGetMemoryInfo");
        fan = (FnFan)GetProcAddress(dll, "nvmlDeviceGetFanSpeed");
        auto getName = (FnName)GetProcAddress(dll, "nvmlDeviceGetName");
        if (!init || !count || !handle || init() != 0) { FreeLibrary(dll); dll = nullptr; return false; }
        unsigned n = 0;
        if (count(&n) != 0 || n == 0 || handle(0, &dev) != 0) { Shutdown(); return false; }
        if (getName) {
            char buf[96] = {};
            if (getName(dev, buf, sizeof(buf)) == 0) { std::string s = buf; name.assign(s.begin(), s.end()); }
        }
        return true;
    }

    void Shutdown() {
        if (dll && shutdown) shutdown();
        if (dll) FreeLibrary(dll);
        dll = nullptr;
        dev = nullptr;
    }

    void Read(SensorData& d) {
        if (!dev) return;
        unsigned v = 0;
        if (temp && temp(dev, 0, &v) == 0) d.gpuTemp = v;
        if (power && power(dev, &v) == 0) d.gpuPower = v / 1000.0;
        Util u{};
        if (util && util(dev, &u) == 0) d.gpuLoad = u.gpu;
        if (clock && clock(dev, 0, &v) == 0) d.gpuClock = v;
        if (clock && clock(dev, 2, &v) == 0) d.gpuMemClock = v;
        Mem m{};
        if (mem && mem(dev, &m) == 0) {
            d.vramUsedMB = double(m.used) / (1024.0 * 1024.0);
            d.vramTotalMB = double(m.total) / (1024.0 * 1024.0);
        }
        d.gpuName = name;
        d.gpuBackend = L"NVIDIA NVML";
    }
};

// ---------------------------------------------------------------- Windows performance counters
struct Perf {
    PDH_HQUERY q = nullptr;
    PDH_HCOUNTER cpuUtil = nullptr, cpuPerf = nullptr, gpuEngine = nullptr, gpuMem = nullptr;
    double baseMHz = 0;
    double lastGpuLoad = -1;
    int gpuRebuild = 0;

    void Init() {
        if (PdhOpenQueryW(nullptr, 0, &q) != ERROR_SUCCESS) { q = nullptr; return; }
        if (PdhAddEnglishCounterW(q, L"\\Processor Information(_Total)\\% Processor Utility", 0, &cpuUtil) != ERROR_SUCCESS) {
            cpuUtil = nullptr;
            PdhAddEnglishCounterW(q, L"\\Processor(_Total)\\% Processor Time", 0, &cpuUtil);
        }
        if (PdhAddEnglishCounterW(q, L"\\Processor Information(_Total)\\% Processor Performance", 0, &cpuPerf) != ERROR_SUCCESS)
            cpuPerf = nullptr;
        AddGpu();
        HKEY k;
        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", 0, KEY_READ, &k) == ERROR_SUCCESS) {
            DWORD mhz = 0, sz = sizeof(mhz);
            if (RegQueryValueExW(k, L"~MHz", nullptr, nullptr, (LPBYTE)&mhz, &sz) == ERROR_SUCCESS) baseMHz = mhz;
            RegCloseKey(k);
        }
        PdhCollectQueryData(q);
    }

    void AddGpu() {
        if (gpuEngine) { PdhRemoveCounter(gpuEngine); gpuEngine = nullptr; }
        if (gpuMem) { PdhRemoveCounter(gpuMem); gpuMem = nullptr; }
        if (PdhAddEnglishCounterW(q, L"\\GPU Engine(*engtype_3D)\\Utilization Percentage", 0, &gpuEngine) != ERROR_SUCCESS)
            gpuEngine = nullptr;
        if (PdhAddEnglishCounterW(q, L"\\GPU Adapter Memory(*)\\Dedicated Usage", 0, &gpuMem) != ERROR_SUCCESS)
            gpuMem = nullptr;
    }

    void Shutdown() {
        if (q) PdhCloseQuery(q);
        q = nullptr;
    }

    template <typename F>
    static bool ForEach(PDH_HCOUNTER c, DWORD fmt, F f) {
        if (!c) return false;
        DWORD bytes = 0, count = 0;
        PDH_STATUS st = PdhGetFormattedCounterArrayW(c, fmt, &bytes, &count, nullptr);
        if (st != (PDH_STATUS)PDH_MORE_DATA || bytes == 0) return false;
        std::vector<uint8_t> buf(bytes);
        auto items = reinterpret_cast<PDH_FMT_COUNTERVALUE_ITEM_W*>(buf.data());
        if (PdhGetFormattedCounterArrayW(c, fmt, &bytes, &count, items) != ERROR_SUCCESS) return false;
        for (DWORD i = 0; i < count; ++i)
            if (items[i].FmtValue.CStatus == PDH_CSTATUS_VALID_DATA || items[i].FmtValue.CStatus == PDH_CSTATUS_NEW_DATA)
                f(items[i].szName, items[i].FmtValue);
        return true;
    }

    static std::wstring Luid(const wchar_t* inst) {
        std::wstring s = inst;
        size_t a = s.find(L"luid_");
        if (a == std::wstring::npos) return s;
        size_t b = s.find(L"_phys", a);
        return s.substr(a, b == std::wstring::npos ? std::wstring::npos : b - a);
    }

    void Read(SensorData& d, bool needGpu) {
        if (!q) return;
        // New processes create new GPU engine instances; refresh the wildcard every ~10 s.
        if (needGpu && ++gpuRebuild >= 10) { gpuRebuild = 0; AddGpu(); }
        if (PdhCollectQueryData(q) != ERROR_SUCCESS) return;
        PDH_FMT_COUNTERVALUE v;
        if (cpuUtil && PdhGetFormattedCounterValue(cpuUtil, PDH_FMT_DOUBLE | PDH_FMT_NOCAP100, nullptr, &v) == ERROR_SUCCESS &&
            v.CStatus == PDH_CSTATUS_VALID_DATA)
            d.cpuLoad = std::min(100.0, std::max(0.0, v.doubleValue));
        if (cpuPerf && baseMHz > 0 &&
            PdhGetFormattedCounterValue(cpuPerf, PDH_FMT_DOUBLE | PDH_FMT_NOCAP100, nullptr, &v) == ERROR_SUCCESS &&
            v.CStatus == PDH_CSTATUS_VALID_DATA && v.doubleValue > 0)
            d.cpuClock = baseMHz * v.doubleValue / 100.0;
        if (!needGpu) return;

        std::map<std::wstring, double> perLuid;
        bool got = ForEach(gpuEngine, PDH_FMT_DOUBLE | PDH_FMT_NOCAP100, [&](const wchar_t* n, const PDH_FMT_COUNTERVALUE& fv) {
            perLuid[Luid(n)] += fv.doubleValue;
        });
        if (got) {
            double best = 0;
            for (auto& kv : perLuid) best = std::max(best, kv.second);
            lastGpuLoad = std::min(100.0, best);
        }
        if (d.gpuLoad < 0) d.gpuLoad = lastGpuLoad;

        if (d.vramUsedMB < 0) {
            double maxBytes = -1;
            ForEach(gpuMem, PDH_FMT_LARGE, [&](const wchar_t*, const PDH_FMT_COUNTERVALUE& fv) {
                maxBytes = std::max(maxBytes, (double)fv.largeValue);
            });
            if (maxBytes > 0) d.vramUsedMB = maxBytes / (1024.0 * 1024.0);
        }
        if (d.gpuBackend.empty()) d.gpuBackend = L"Windows";
    }
};

} // namespace

struct Sensors::Impl {
    Adl adl;
    Nvml nvml;
    Perf perf;
    bool hasAdl = false, hasNvml = false;
    std::mutex mu;
    std::condition_variable cv;
    SensorData data;
    std::thread th;
    bool stop = false;
    int interval = 1000;

    void Run() {
        hasAdl = adl.Init();
        if (!hasAdl) hasNvml = nvml.Init();
        perf.Init();
        while (true) {
            SensorData d;
            if (hasAdl) adl.Read(d);
            else if (hasNvml) nvml.Read(d);
            perf.Read(d, true);
            MEMORYSTATUSEX ms{};
            ms.dwLength = sizeof(ms);
            if (GlobalMemoryStatusEx(&ms)) {
                d.ramTotalMB = double(ms.ullTotalPhys) / (1024.0 * 1024.0);
                d.ramUsedMB = double(ms.ullTotalPhys - ms.ullAvailPhys) / (1024.0 * 1024.0);
            }
            std::unique_lock<std::mutex> lock(mu);
            data = d;
            if (cv.wait_for(lock, std::chrono::milliseconds(interval), [&] { return stop; })) break;
        }
        if (hasAdl) adl.Shutdown();
        if (hasNvml) nvml.Shutdown();
        perf.Shutdown();
    }
};

Sensors::Sensors() : impl_(new Impl) {}
Sensors::~Sensors() { Stop(); delete impl_; }

void Sensors::Start(int intervalMs) {
    if (impl_->th.joinable()) return;
    impl_->interval = intervalMs;
    impl_->stop = false;
    impl_->th = std::thread([this] { impl_->Run(); });
}

void Sensors::Stop() {
    {
        std::lock_guard<std::mutex> lock(impl_->mu);
        impl_->stop = true;
    }
    impl_->cv.notify_all();
    if (impl_->th.joinable()) impl_->th.join();
}

SensorData Sensors::Get() {
    std::lock_guard<std::mutex> lock(impl_->mu);
    return impl_->data;
}
