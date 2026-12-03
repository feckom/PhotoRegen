#pragma once
#include <cstdint>
#include <string>
#include <functional>
#include <atomic>

bool DownloadFileWinHttp(
    const std::wstring& url,
    const std::wstring& destPath,
    std::atomic<bool>& cancelFlag,
    std::function<void(uint64_t downloaded, uint64_t total)> onProgress,
    std::wstring& outError
);
