#include "vram_detector.h"
#include <windows.h>
#include <dxgi.h>
#include <vector>

GpuInfo DetectPrimaryGpu() {
    GpuInfo best;
    IDXGIFactory1* pFactory = nullptr;
    if (FAILED(CreateDXGIFactory1(__uuidof(IDXGIFactory1), reinterpret_cast<void**>(&pFactory)))) {
        best.name = L"Unknown GPU (DXGI init failed)";
        return best;
    }

    IDXGIAdapter1* pAdapter = nullptr;
    SIZE_T maxVram = 0;

    for (UINT i = 0; pFactory->EnumAdapters1(i, &pAdapter) != DXGI_ERROR_NOT_FOUND; ++i) {
        DXGI_ADAPTER_DESC1 desc;
        if (SUCCEEDED(pAdapter->GetDesc1(&desc))) {
            if (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) {
                pAdapter->Release();
                continue;
            }
            if (desc.DedicatedVideoMemory > maxVram) {
                maxVram = desc.DedicatedVideoMemory;
                best.name = desc.Description;
                best.vramGB = static_cast<double>(desc.DedicatedVideoMemory) / (1024.0 * 1024.0 * 1024.0);
                best.detected = true;
            }
        }
        pAdapter->Release();
    }

    pFactory->Release();
    if (!best.detected) {
        best.name = L"No Hardware GPU Detected";
    }
    return best;
}
