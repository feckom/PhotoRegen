#pragma once
#include <atomic>
#include <functional>
#include <string>

// True when bin\sd.exe exists.
bool InferenceBackendPresent(const std::wstring& binDir);

// Downloads the latest stable-diffusion.cpp Windows CUDA 12 build and the matching
// CUDA runtime from GitHub, stages the ZIPs in tmpDir and extracts them into binDir.
// Afterwards binDir\sd.exe is ensured (copied from sd-cli.exe if the release ships only that).
bool InstallInferenceBackend(
    const std::wstring& binDir,
    const std::wstring& tmpDir,
    std::atomic<bool>& cancelFlag,
    std::function<void(const std::wstring& line)> onLog,
    std::function<void(int percent)> onProgress,
    std::wstring& outError
);
