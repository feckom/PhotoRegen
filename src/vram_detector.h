#pragma once
#include <string>

struct GpuInfo {
    std::wstring name;
    double vramGB = 0.0;
    bool detected = false;
};

GpuInfo DetectPrimaryGpu();
