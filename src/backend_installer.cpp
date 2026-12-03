#include "backend_installer.h"
#include "downloader.h"
#include <windows.h>
#include <vector>

static const wchar_t* kReleaseApiUrl = L"https://api.github.com/repos/leejet/stable-diffusion.cpp/releases/latest";
static const char* kSdAssetMarker = "bin-win-cuda12-x64.zip";
static const char* kCudartAssetMarker = "cudart-sd-bin-win-cu12-x64.zip";

static bool FileExistsW(const std::wstring& path) {
    DWORD attr = GetFileAttributesW(path.c_str());
    return (attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY));
}

static bool ReadWholeFile(const std::wstring& path, std::string& out) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    out.clear();
    char buf[4096];
    DWORD got = 0;
    while (ReadFile(h, buf, sizeof(buf), &got, nullptr) && got > 0) out.append(buf, got);
    CloseHandle(h);
    return true;
}

static void EnsureDirW(const std::wstring& dir) {
    CreateDirectoryW(dir.c_str(), nullptr);   // fails harmlessly when it already exists
}

bool InferenceBackendPresent(const std::wstring& binDir) {
    return FileExistsW(binDir + L"\\sd.exe");
}

// Collects every "browser_download_url" value from GitHub's release JSON.
static std::vector<std::string> FindDownloadUrls(const std::string& json) {
    std::vector<std::string> urls;
    const std::string key = "\"browser_download_url\"";
    size_t pos = 0;
    while ((pos = json.find(key, pos)) != std::string::npos) {
        size_t colon = json.find(':', pos + key.size());
        if (colon == std::string::npos) break;
        size_t q1 = json.find('"', colon + 1);
        if (q1 == std::string::npos) break;
        size_t q2 = json.find('"', q1 + 1);
        if (q2 == std::string::npos) break;
        urls.push_back(json.substr(q1 + 1, q2 - q1 - 1));
        pos = q2;
    }
    return urls;
}

static std::string FindUrlContaining(const std::vector<std::string>& urls, const char* marker) {
    for (const auto& u : urls) {
        if (u.find(marker) != std::string::npos) return u;
    }
    return "";
}

static std::wstring ToWide(const std::string& s) {
    return std::wstring(s.begin(), s.end());   // release URLs and file names are ASCII
}

static std::wstring FileNameFromUrl(const std::string& url) {
    size_t slash = url.find_last_of('/');
    return ToWide(slash == std::string::npos ? url : url.substr(slash + 1));
}

// Runs a command line, waits for it to finish and reports success (exit code 0).
static bool RunAndWait(const std::wstring& cmdLine, std::wstring& outError) {
    STARTUPINFOW si = {};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi = {};
    std::wstring cmd = cmdLine;
    if (!CreateProcessW(nullptr, &cmd[0], nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        outError = L"Failed to start: " + cmdLine.substr(0, 80) + L" (error " + std::to_wstring(GetLastError()) + L")";
        return false;
    }
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD exitCode = 1;
    GetExitCodeProcess(pi.hProcess, &exitCode);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    if (exitCode != 0) {
        outError = L"Command exited with code " + std::to_wstring(exitCode) + L": " + cmdLine.substr(0, 80);
        return false;
    }
    return true;
}

// tar.exe ships with Windows 10/11 (bsdtar) and extracts ZIP archives.
static bool ExtractZip(const std::wstring& zipPath, const std::wstring& destDir, std::wstring& outError) {
    wchar_t sysDir[MAX_PATH] = {};
    GetSystemDirectoryW(sysDir, MAX_PATH);
    std::wstring tar = std::wstring(sysDir) + L"\\tar.exe";
    std::wstring cmd = L"\"" + tar + L"\" -xf \"" + zipPath + L"\" -C \"" + destDir + L"\"";
    return RunAndWait(cmd, outError);
}

bool InstallInferenceBackend(
    const std::wstring& binDir,
    const std::wstring& tmpDir,
    std::atomic<bool>& cancelFlag,
    std::function<void(const std::wstring& line)> onLog,
    std::function<void(int percent)> onProgress,
    std::wstring& outError
) {
    EnsureDirW(binDir);
    EnsureDirW(tmpDir);

    // 1) Find the current release assets via the GitHub API.
    if (onLog) onLog(L"[BACKEND] Looking up latest stable-diffusion.cpp release...");
    const std::wstring jsonPath = tmpDir + L"\\sd_release.json";
    DeleteFileW(jsonPath.c_str());
    if (!DownloadFileWinHttp(kReleaseApiUrl, jsonPath, cancelFlag, nullptr, outError)) {
        outError = L"Release lookup failed: " + outError;
        return false;
    }

    std::string json;
    if (!ReadWholeFile(jsonPath, json)) { outError = L"Cannot read release info."; return false; }
    DeleteFileW(jsonPath.c_str());

    const auto urls = FindDownloadUrls(json);
    const std::string sdUrl = FindUrlContaining(urls, kSdAssetMarker);
    const std::string rtUrl = FindUrlContaining(urls, kCudartAssetMarker);
    if (sdUrl.empty() || rtUrl.empty()) {
        outError = L"Release does not contain the expected CUDA 12 assets (" +
                   ToWide(kSdAssetMarker) + L" / " + ToWide(kCudartAssetMarker) + L").";
        return false;
    }

    // 2) Download both archives (progress 0-50 and 50-100), then extract into bin\.
    const std::string assets[] = { sdUrl, rtUrl };
    for (int i = 0; i < 2; ++i) {
        const std::wstring zipPath = tmpDir + L"\\" + FileNameFromUrl(assets[i]);
        if (onLog) onLog(L"[BACKEND] Downloading " + FileNameFromUrl(assets[i]));
        bool ok = DownloadFileWinHttp(
            ToWide(assets[i]), zipPath, cancelFlag,
            [&](uint64_t dl, uint64_t total) {
                int pct = (total > 0) ? static_cast<int>((dl * 100) / total) : 0;
                if (onProgress) onProgress((i * 100 + pct) / 2);
            },
            outError);
        if (!ok) return false;

        if (onLog) onLog(L"[BACKEND] Extracting " + FileNameFromUrl(assets[i]) + L" -> bin\\");
        if (!ExtractZip(zipPath, binDir, outError)) return false;
        DeleteFileW(zipPath.c_str());
    }

    // 3) Newer releases ship sd-cli.exe; the app expects sd.exe.
    const std::wstring cli = binDir + L"\\sd-cli.exe";
    if (FileExistsW(cli)) {
        CopyFileW(cli.c_str(), (binDir + L"\\sd.exe").c_str(), FALSE);
    }

    if (!InferenceBackendPresent(binDir)) {
        outError = L"Extraction finished but bin\\sd.exe is missing.";
        return false;
    }
    if (onLog) onLog(L"[BACKEND] Inference backend installed in bin\\");
    return true;
}
