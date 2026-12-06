#include "downloader.h"
#include <windows.h>
#include <winhttp.h>
#include <fstream>
#include <vector>

// Sťahovanie cez WinHTTP s pokračovaním z čiastočného súboru (.part).
// Ak server podporuje HTTP Range (206), pokračuje sa od poslednej uloženej pozície;
// inak (200) sa súbor sťahuje od začiatku.
bool DownloadFileWinHttp(
    const std::wstring& url,
    const std::wstring& destPath,
    std::atomic<bool>& cancelFlag,
    std::function<void(uint64_t downloaded, uint64_t total)> onProgress,
    std::wstring& outError
) {
    URL_COMPONENTSW uc = {};
    uc.dwStructSize = sizeof(uc);
    wchar_t host[256] = {};
    wchar_t path[2048] = {};
    uc.lpszHostName = host;
    uc.dwHostNameLength = _countof(host);
    uc.lpszUrlPath = path;
    uc.dwUrlPathLength = _countof(path);

    if (!WinHttpCrackUrl(url.c_str(), 0, 0, &uc)) {
        outError = L"Invalid download URL (WinHttpCrackUrl error " + std::to_wstring(GetLastError()) + L").";
        return false;
    }

    std::wstring tempPath = destPath + L".part";

    // Zistí, koľko bajtov už máme z predchádzajúceho pokusu.
    uint64_t resumeOffset = 0;
    {
        WIN32_FILE_ATTRIBUTE_DATA fad = {};
        if (GetFileAttributesExW(tempPath.c_str(), GetFileExInfoStandard, &fad)) {
            resumeOffset = (static_cast<uint64_t>(fad.nFileSizeHigh) << 32) | fad.nFileSizeLow;
        }
    }

    HINTERNET hSession = WinHttpOpen(L"PhotoRegen/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hSession) {
        outError = L"WinHttpOpen failed (error " + std::to_wstring(GetLastError()) + L").";
        return false;
    }

    // resolve, connect, send, receive — receive timeout 120 s, aby pomalé CDN spojenie nepadalo.
    WinHttpSetTimeouts(hSession, 30000, 30000, 30000, 120000);

    HINTERNET hConnect = WinHttpConnect(hSession, host, uc.nPort, 0);
    if (!hConnect) {
        DWORD err = GetLastError();
        WinHttpCloseHandle(hSession);
        outError = L"WinHttpConnect failed (error " + std::to_wstring(err) + L").";
        return false;
    }

    DWORD flags = (uc.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
    HINTERNET hRequest = WinHttpOpenRequest(hConnect, L"GET", path, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
    if (!hRequest) {
        DWORD err = GetLastError();
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        outError = L"WinHttpOpenRequest failed (error " + std::to_wstring(err) + L").";
        return false;
    }

    DWORD redirectPolicy = WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS;
    WinHttpSetOption(hRequest, WINHTTP_OPTION_REDIRECT_POLICY, &redirectPolicy, sizeof(redirectPolicy));

    std::wstring headers;
    if (resumeOffset > 0) {
        headers = L"Range: bytes=" + std::to_wstring(resumeOffset) + L"-\r\n";
    }

    if (!WinHttpSendRequest(hRequest,
                            headers.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : headers.c_str(),
                            headers.empty() ? 0 : static_cast<DWORD>(-1L),
                            WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !WinHttpReceiveResponse(hRequest, nullptr)) {
        DWORD err = GetLastError();
        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        outError = L"HTTP request failed (error " + std::to_wstring(err) + L"). Skontroluj sieť alebo URL.";
        return false;
    }

    DWORD statusCode = 0;
    DWORD statusSize = sizeof(statusCode);
    WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &statusCode, &statusSize, WINHTTP_NO_HEADER_INDEX);
    if (statusCode == 416 && resumeOffset > 0) {
        // Stale or oversized .part file: delete it and retry from byte 0.
        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        DeleteFileW(tempPath.c_str());
        return DownloadFileWinHttp(url, destPath, cancelFlag, onProgress, outError);
    }
    if (statusCode < 200 || statusCode >= 300) {
        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        outError = L"HTTP error status: " + std::to_wstring(statusCode);
        return false;
    }

    // 206 = server pokračuje od Range; 200 = posiela celý súbor, začíname od nuly.
    bool partial = (statusCode == 206);
    if (!partial) resumeOffset = 0;

    wchar_t contentLenBuf[64] = {};
    DWORD contentLenSize = sizeof(contentLenBuf);
    uint64_t totalBytes = 0;
    if (WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_CONTENT_LENGTH, WINHTTP_HEADER_NAME_BY_INDEX, contentLenBuf, &contentLenSize, WINHTTP_NO_HEADER_INDEX)) {
        totalBytes = _wcstoui64(contentLenBuf, nullptr, 10) + resumeOffset;
    }

    std::ios::openmode mode = std::ios::binary | (partial ? std::ios::app : std::ios::trunc);
    std::ofstream ofs(tempPath.c_str(), mode);
    if (!ofs.is_open()) {
        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        outError = L"Failed to open destination file for writing: " + tempPath;
        return false;
    }

    std::vector<char> buffer(65536);
    uint64_t downloaded = resumeOffset;
    DWORD bytesAvail = 0;
    bool ok = true;

    while (!cancelFlag.load()) {
        if (!WinHttpQueryDataAvailable(hRequest, &bytesAvail)) {
            ok = false;
            outError = L"WinHttpQueryDataAvailable failed (error " + std::to_wstring(GetLastError()) +
                       L") at " + std::to_wstring(downloaded) + L" bytes. Spusti sťahovanie znova – pokračuje sa z .part súboru.";
            break;
        }
        if (bytesAvail == 0) break;

        DWORD toRead = (bytesAvail > buffer.size()) ? static_cast<DWORD>(buffer.size()) : bytesAvail;
        DWORD bytesRead = 0;
        if (!WinHttpReadData(hRequest, buffer.data(), toRead, &bytesRead)) {
            ok = false;
            outError = L"WinHttpReadData failed (error " + std::to_wstring(GetLastError()) +
                       L") at " + std::to_wstring(downloaded) + L" bytes. Spusti sťahovanie znova – pokračuje sa z .part súboru.";
            break;
        }
        if (bytesRead == 0) break;

        ofs.write(buffer.data(), bytesRead);
        if (!ofs) {
            ok = false;
            outError = L"Failed to write to disk (disk full or I/O error): " + tempPath;
            break;
        }
        downloaded += bytesRead;
        if (onProgress) onProgress(downloaded, totalBytes);
    }

    ofs.close();
    WinHttpCloseHandle(hRequest);
    WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);

    if (cancelFlag.load()) {
        // Čiastočný súbor necháme, aby sa dal neskôr dokončiť.
        outError = L"Download cancelled.";
        return false;
    }

    if (!ok) {
        // .part ponechávame, sťahovanie sa dá zopakovať od uloženej pozície.
        return false;
    }

    if (totalBytes > 0 && downloaded != totalBytes) {
        outError = L"Incomplete download: " + std::to_wstring(downloaded) + L" of " + std::to_wstring(totalBytes) + L" bytes.";
        return false;
    }

    if (!MoveFileExW(tempPath.c_str(), destPath.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        outError = L"Failed to finalize downloaded file (error " + std::to_wstring(GetLastError()) + L").";
        return false;
    }

    return true;
}
