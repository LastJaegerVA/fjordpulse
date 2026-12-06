// Fjordpulse - hardware sensors (AMD ADL, NVIDIA NVML, Windows performance counters).
// Copyright (c) 2026 Jonas Olsen-Sund (LastJaegerVA). MIT License.
#pragma once
#include "common.h"

struct SensorData {
    // -1 means "not available"
    double gpuTemp = -1, gpuHotspot = -1, gpuLoad = -1, gpuPower = -1, gpuClock = -1, gpuMemClock = -1, gpuFan = -1;
    double vramUsedMB = -1, vramTotalMB = -1;
    double cpuLoad = -1, cpuClock = -1;
    double ramUsedMB = -1, ramTotalMB = -1;
    std::wstring gpuName;
    std::wstring gpuBackend; // "AMD ADL", "NVIDIA NVML", "Windows"
};

class Sensors {
public:
    Sensors();
    ~Sensors();
    void Start(int intervalMs = 1000);
    void Stop();
    SensorData Get();

private:
    struct Impl;
    Impl* impl_;
};
