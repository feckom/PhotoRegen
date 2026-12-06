#include "inference.h"
#include <windows.h>
#include <sstream>
#include <iomanip>
#include <algorithm>

static std::wstring Utf8ToWide(const std::string& s) {
    if (s.empty()) return L"";
    int len = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring out(len, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), &out[0], len);
    return out;
}

static bool FileExistsW(const std::wstring& path) {
    DWORD attr = GetFileAttributesW(path.c_str());
    return (attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY));
}

// Sanitizes a prompt for CreateProcessW double-quoted arguments:
// replaces newlines with spaces, removes embedded quotes, and avoids trailing backslash escaping the closing quote.
static std::wstring SanitizeArg(const std::wstring& s) {
    std::wstring out;
    out.reserve(s.size());
    for (wchar_t ch : s) {
        if (ch == L'\r' || ch == L'\n') {
            out.push_back(L' ');
        } else if (ch == L'"') {
            out.push_back(L'\'');
        } else {
            out.push_back(ch);
        }
    }
    while (!out.empty() && out.back() == L'\\') {
        out.pop_back();
    }
    return out;
}

bool RunInferenceSubprocess(
    const InferenceParams& params,
    std::atomic<bool>& cancelFlag,
    std::function<void(const std::wstring& line)> onLog,
    std::function<void(int percent)> onProgress,
    std::wstring& outError
) {
    if (!FileExistsW(params.sdExePath)) {
        outError = L"Inference binary not found at: " + params.sdExePath +
                   L"\r\nPlace stable-diffusion.cpp (sd.exe) in bin\\sd.exe";
        return false;
    }

    // Split-component models (Flux GGUF) must be given as --diffusion-model plus
    // separate --vae / --clip_l / --t5xxl; -m would make sd.exe look for the VAE
    // and text encoders inside the diffusion-only GGUF and fail.
    const bool splitComponents = !params.vaePath.empty() || !params.llmPath.empty();
    const std::wstring companions[] = { params.vaePath, params.clipLPath, params.t5xxlPath, params.llmPath };
    for (const auto& p : companions) {
        if (!p.empty() && !FileExistsW(p)) {
            outError = L"Missing model file: " + p + L"\r\nClick Download to fetch the missing files.";
            return false;
        }
    }

    std::wostringstream cmd;
    cmd << L"\"" << params.sdExePath << L"\""
        << (splitComponents ? L" --diffusion-model \"" : L" -m \"") << params.modelPath << L"\"";
    if (!params.vaePath.empty())   cmd << L" --vae \"" << params.vaePath << L"\"";
    if (!params.clipLPath.empty()) cmd << L" --clip_l \"" << params.clipLPath << L"\"";
    if (!params.t5xxlPath.empty()) cmd << L" --t5xxl \"" << params.t5xxlPath << L"\"";
    if (!params.llmPath.empty())   cmd << L" --llm \"" << params.llmPath << L"\"";
    cmd << L" -i \"" << params.inputImagePath << L"\""
        << L" -o \"" << params.outputImagePath << L"\""
        << L" -p \"" << SanitizeArg(params.positivePrompt) << L"\""
        << L" -n \"" << SanitizeArg(params.negativePrompt) << L"\""
        << L" --strength " << std::fixed << std::setprecision(2) << params.denoiseStrength
        << L" --steps " << params.steps
        << L" --sampling-method " << params.samplingMethod
        << L" --cfg-scale " << std::fixed << std::setprecision(2) << params.cfgScale
        << L" -s " << params.seed;

    if (params.vaeTiling) cmd << L" --vae-tiling";
    if (params.flashAttn) cmd << L" --flash-attn on";
    if (params.useMmap)   cmd << L" --mmap";
    if (params.reserveFreeVram) cmd << L" --max-vram -1";
    // --clip-on-cpu and --vae-on-cpu are deprecated; set placement via --backend.
    if (params.clipOnCpu && params.vaeOnCpu) {
        cmd << L" --backend te=cpu,vae=cpu";
    } else if (params.clipOnCpu) {
        cmd << L" --backend te=cpu";
    } else if (params.vaeOnCpu) {
        cmd << L" --backend vae=cpu";
    }
    if (params.offloadToCpu) cmd << L" --offload-to-cpu";
    if (params.useControlNet) {
        cmd << L" --control-strength " << std::fixed << std::setprecision(2) << params.controlNetStrength;
    }

    std::wstring cmdStr = cmd.str();
    if (onLog) onLog(L"[CMD] " + cmdStr);

    SECURITY_ATTRIBUTES sa = {};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;

    HANDLE hReadPipe = nullptr, hWritePipe = nullptr;
    if (!CreatePipe(&hReadPipe, &hWritePipe, &sa, 0)) {
        outError = L"CreatePipe failed.";
        return false;
    }
    SetHandleInformation(hReadPipe, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOW si = {};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    si.hStdOutput = hWritePipe;
    si.hStdError = hWritePipe;

    PROCESS_INFORMATION pi = {};
    std::wstring mutableCmd = cmdStr;
    if (!CreateProcessW(nullptr, &mutableCmd[0], nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        CloseHandle(hReadPipe);
        CloseHandle(hWritePipe);
        outError = L"Failed to launch sd.exe (CreateProcessW error " + std::to_wstring(GetLastError()) + L").";
        return false;
    }
    CloseHandle(hWritePipe);

    char buf[1024];
    std::string lineAccum;
    DWORD bytesRead = 0;

    auto processLines = [&](bool flushAll) {
        size_t nl;
        while ((nl = lineAccum.find_first_of("\r\n")) != std::string::npos) {
            std::string line = lineAccum.substr(0, nl);
            lineAccum.erase(0, nl + 1);
            if (!line.empty() && onLog) {
                onLog(Utf8ToWide(line));
            }
            // Parse percentage if present (e.g. "50%" or "step 10/20")
            size_t pctPos = line.find('%');
            if (pctPos != std::string::npos && pctPos > 0) {
                size_t numStart = line.find_last_not_of("0123456789", pctPos - 1);
                std::string numStr = (numStart == std::string::npos) ? line.substr(0, pctPos) : line.substr(numStart + 1, pctPos - numStart - 1);
                if (!numStr.empty() && onProgress) {
                    int pct = std::clamp(std::atoi(numStr.c_str()), 0, 100);
                    onProgress(pct);
                }
            }
        }
        if (flushAll && !lineAccum.empty()) {
            if (onLog) onLog(Utf8ToWide(lineAccum));
            lineAccum.clear();
        }
    };

    while (true) {
        if (cancelFlag.load()) {
            TerminateProcess(pi.hProcess, 1);
            outError = L"Inference cancelled by user.";
            break;
        }

        DWORD avail = 0;
        if (!PeekNamedPipe(hReadPipe, nullptr, 0, nullptr, &avail, nullptr)) break;
        if (avail == 0) {
            if (WaitForSingleObject(pi.hProcess, 50) == WAIT_OBJECT_0) {
                // Drain any remaining bytes written just before the process exited.
                while (PeekNamedPipe(hReadPipe, nullptr, 0, nullptr, &avail, nullptr) && avail > 0) {
                    if (!ReadFile(hReadPipe, buf, sizeof(buf) - 1, &bytesRead, nullptr) || bytesRead == 0) break;
                    buf[bytesRead] = '\0';
                    lineAccum += buf;
                    processLines(false);
                }
                break;
            }
            continue;
        }

        if (!ReadFile(hReadPipe, buf, sizeof(buf) - 1, &bytesRead, nullptr) || bytesRead == 0) break;
        buf[bytesRead] = '\0';
        lineAccum += buf;
        processLines(false);
    }
    processLines(true);

    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD exitCode = 1;
    GetExitCodeProcess(pi.hProcess, &exitCode);

    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    CloseHandle(hReadPipe);

    if (cancelFlag.load()) return false;
    if (exitCode != 0) {
        outError = L"sd.exe exited with code " + std::to_wstring(exitCode);
        return false;
    }
    if (onProgress) onProgress(100);
    return true;
}
