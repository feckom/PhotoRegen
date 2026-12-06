#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>
#include <dwmapi.h>
#include <uxtheme.h>
#include <gdiplus.h>
#include <string>
#include <cstring>
#include <vector>
#include <thread>
#include <atomic>
#include <random>
#include <sstream>
#include <iomanip>

#include "resource.h"
#include "vram_detector.h"
#include "model_manifest.h"
#include "downloader.h"
#include "backend_installer.h"
#include "inference.h"
#include "image_canvas.h"
#include "postprocess.h"
#include <memory>

#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif

using namespace Gdiplus;

static HINSTANCE g_hInst = nullptr;
static HWND g_hMain = nullptr;
static HWND g_hCanvas = nullptr;
static HWND g_hLog = nullptr;
static HWND g_hProgress = nullptr;
static HWND g_hStatus = nullptr;

static HWND g_hModelCombo = nullptr;
static HWND g_hBtnDownload = nullptr;
static HWND g_hEditInput = nullptr;
static HWND g_hEditPos = nullptr;
static HWND g_hEditNeg = nullptr;
static HWND g_hSliderDenoise = nullptr;
static HWND g_hLblDenoise = nullptr;
static HWND g_hEditSteps = nullptr;
static HWND g_hEditCfg = nullptr;
static HWND g_hEditSeed = nullptr;
static HWND g_hChkControlNet = nullptr;
static HWND g_hSliderControlNet = nullptr;
static HWND g_hLblControlNet = nullptr;
static HWND g_hChkVaeTiling = nullptr;
static HWND g_hChkClipCpu = nullptr;
static HWND g_hChkOffloadCpu = nullptr;
static HWND g_hComboUpscale = nullptr;
static HWND g_hChkSmooth = nullptr;
static HWND g_hComboVram = nullptr;
static void AppendLog(const std::wstring& msg);

// VRAM tiers (rows of the per-model preset tables below).
static const wchar_t* kVramTierLabels[] = {
    L"4 GB VRAM", L"6 GB VRAM", L"8 GB VRAM", L"12 GB VRAM", L"16 GB VRAM",
};
static const int kVramTierCount = static_cast<int>(sizeof(kVramTierLabels) / sizeof(kVramTierLabels[0]));
static const int kVramTierDefault = 1; // 6 GB

// Memory-saving flags for one model at one VRAM tier.
// offload:     --offload-to-cpu (weights kept in RAM, loaded into VRAM only when needed; uses system RAM)
// teCpu:       --backend te=cpu (text encoders run on CPU)
// tiling:      --vae-tiling
// vaeOnCpu:    --backend vae=cpu (VAE runs on CPU to avoid decode/encode VRAM spikes on <=4 GB)
// flashAttn:   --flash-attn on (reduces attention VRAM usage and speeds up inference)
// useMmap:     --mmap (memory-map weights to reduce peak RAM when offloading)
// reserveVram: --max-vram -1 (reserve 1 GiB free VRAM for OS/DWM on <=8 GB GPUs)
struct Preset {
    bool offload;
    bool teCpu;
    bool tiling;
    bool vaeOnCpu;
    bool flashAttn;
    bool useMmap;
    bool reserveVram;
};

// Presets per model, indexed by tier: 4, 6, 8, 12, 16 GB.
static const Preset kPresetFlux[5] = {
    { true,  true,  true,  true,  true, true,  true  },   // 4 GB:  offload + CPU TE + CPU VAE + FA + mmap
    { true,  true,  true,  false, true, true,  true  },   // 6 GB:  offload + CPU TE + VAE tiling + FA + mmap
    { true,  true,  true,  false, true, true,  true  },   // 8 GB:  weights still tight, keep offload + FA
    { false, true,  true,  false, true, false, false },   // 12 GB: text encoders on CPU, weights fit in VRAM
    { false, false, false, false, true, false, false },   // 16 GB: everything on GPU with Flash Attention
};
static const Preset kPresetZImage[5] = {
    { true,  true,  true,  true,  true, true,  true  },   // 4 GB:  offload + CPU TE + CPU VAE + FA + mmap
    { true,  true,  true,  false, true, true,  true  },   // 6 GB:  offload + CPU TE + VAE tiling + FA + mmap
    { false, true,  true,  false, true, false, true  },   // 8 GB:  diffusion fits, text encoder on CPU + FA
    { false, false, true,  false, true, false, false },   // 12 GB
    { false, false, false, false, true, false, false },   // 16 GB
};
static const Preset kPresetSdxl[5] = {
    { true,  true,  true,  true,  true, true,  true  },   // 4 GB:  offload + CPU TE + CPU VAE + FA + mmap
    { true,  true,  true,  false, true, true,  true  },   // 6 GB:  offload + CPU TE + VAE tiling + FA + mmap
    { true,  true,  true,  false, true, true,  true  },   // 8 GB:  checkpoint 6.9 GB, keep offload + CPU TE + FA
    { false, false, true,  false, true, false, false },   // 12 GB
    { false, false, false, false, true, false, false },   // 16 GB
};

// Preset for a model id from models_manifest.json. Unknown ids use a generic rule.
static Preset PresetFor(const std::wstring& modelId, int tier) {
    if (tier < 0 || tier >= kVramTierCount) tier = kVramTierDefault;
    if (modelId == L"flux1-dev-q4k") return kPresetFlux[tier];
    if (modelId == L"z-image-turbo") return kPresetZImage[tier];
    if (modelId == L"sdxl-turbo")    return kPresetSdxl[tier];
    const bool low = tier <= 2;   // 4-8 GB: offload + CPU text encoder + reserve VRAM
    const bool ultraLow = tier == 0; // 4 GB: also run VAE on CPU
    return { low, low, true, ultraLow, true, low, low };
}

// Maps detected VRAM (GB) to the closest tier.
static int VramTierForGb(double gb) {
    if (gb <= 4.5)  return 0;
    if (gb <= 6.5)  return 1;
    if (gb <= 8.5)  return 2;
    if (gb <= 12.5) return 3;
    return 4;
}

static void ApplyVramProfile(int tier, const std::wstring& modelId, bool logIt) {
    if (tier < 0 || tier >= kVramTierCount) return;
    const Preset p = PresetFor(modelId, tier);
    SendMessageW(g_hChkVaeTiling, BM_SETCHECK, p.tiling ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(g_hChkClipCpu, BM_SETCHECK, p.teCpu ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(g_hChkOffloadCpu, BM_SETCHECK, p.offload ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(g_hComboVram, CB_SETCURSEL, tier, 0);
    if (logIt) {
        AppendLog(std::wstring(L"[VRAM] ") + kVramTierLabels[tier] + L" / " + modelId +
                  L" -> offload-to-cpu=" + (p.offload ? L"on" : L"off") +
                  L", te=cpu=" + (p.teCpu ? L"on" : L"off") +
                  L", vae=cpu=" + (p.vaeOnCpu ? L"on" : L"off") +
                  L", vae-tiling=" + (p.tiling ? L"on" : L"off") +
                  L", flash-attn=" + (p.flashAttn ? L"on" : L"off") +
                  L", mmap=" + (p.useMmap ? L"on" : L"off") +
                  L", max-vram=" + (p.reserveVram ? L"-1" : L"auto"));
    }
}
static HWND g_hBtnGenerate = nullptr;
static HWND g_hBtnCancel = nullptr;
static HWND g_hBtnSave = nullptr;

static bool g_logVisible = true;
static std::vector<ModelEntry> g_models;
static GpuInfo g_gpu;
static std::atomic<bool> g_isBusy{false};
static std::atomic<bool> g_cancelFlag{false};
static std::wstring g_exeDir;
static std::wstring g_lastOutputPath;
static bool g_pendingGenerate = false;   // set when Generate was pressed with missing files

static std::wstring GetExeDir() {
    wchar_t buf[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, buf, MAX_PATH);
    std::wstring s(buf);
    size_t pos = s.find_last_of(L"\\/");
    return (pos != std::wstring::npos) ? s.substr(0, pos) : L".";
}

// All runtime paths live under the application folder so the program stays portable.
static std::wstring BinDir() { return g_exeDir + L"\\bin"; }
static std::wstring ModelsDir() { return g_exeDir + L"\\models"; }
static std::wstring TmpDir() { return g_exeDir + L"\\.cache\\tmp"; }

static bool FileExistsW(const std::wstring& path) {
    DWORD attr = GetFileAttributesW(path.c_str());
    return (attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY));
}

static void PostLog(const std::wstring& msg) {
    if (!g_hMain) return;
    auto* p = new std::wstring(msg);
    if (!PostMessageW(g_hMain, WM_APP_LOG, 0, reinterpret_cast<LPARAM>(p))) {
        delete p;
    }
}

static void AppendLog(const std::wstring& msg) {
    if (!g_hLog) return;
    int len = GetWindowTextLengthW(g_hLog);
    SendMessageW(g_hLog, EM_SETSEL, len, len);
    std::wstring line = msg + L"\r\n";
    SendMessageW(g_hLog, EM_REPLACESEL, FALSE, reinterpret_cast<LPARAM>(line.c_str()));
}

static void SetStatus(const std::wstring& text) {
    if (g_hStatus) SetWindowTextW(g_hStatus, text.c_str());
}

static void UpdateSliderLabels() {
    int dPos = static_cast<int>(SendMessageW(g_hSliderDenoise, TBM_GETPOS, 0, 0));
    std::wostringstream ds;
    ds << L"Denoise: " << std::fixed << std::setprecision(2) << (dPos / 100.0);
    SetWindowTextW(g_hLblDenoise, ds.str().c_str());

    int cPos = static_cast<int>(SendMessageW(g_hSliderControlNet, TBM_GETPOS, 0, 0));
    std::wostringstream cs;
    cs << L"ControlNet: " << std::fixed << std::setprecision(2) << (cPos / 100.0);
    SetWindowTextW(g_hLblControlNet, cs.str().c_str());
}

static void RefreshModels() {
    const int prevSel = static_cast<int>(SendMessageW(g_hModelCombo, CB_GETCURSEL, 0, 0));
    std::wstring manifestPath = ModelsDir() + L"\\models_manifest.json";
    g_models = LoadModelManifest(manifestPath, ModelsDir());

    SendMessageW(g_hModelCombo, CB_RESETCONTENT, 0, 0);
    for (const auto& m : g_models) {
        std::wstring label = m.name + (m.isDownloaded ? L" [Ready]" : L" [Not Downloaded]");
        SendMessageW(g_hModelCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.c_str()));
    }
    if (!g_models.empty()) {
        int sel = (prevSel >= 0 && prevSel < static_cast<int>(g_models.size())) ? prevSel : 0;
        SendMessageW(g_hModelCombo, CB_SETCURSEL, sel, 0);
    }
}

static void ApplySelectedModelDefaults() {
    int idx = static_cast<int>(SendMessageW(g_hModelCombo, CB_GETCURSEL, 0, 0));
    if (idx < 0 || idx >= static_cast<int>(g_models.size())) return;
    const auto& m = g_models[idx];
    SetWindowTextW(g_hEditSteps, std::to_wstring(m.defaultSteps).c_str());
    std::wostringstream cfg;
    cfg << std::fixed << std::setprecision(1) << m.defaultCfg;
    SetWindowTextW(g_hEditCfg, cfg.str().c_str());
    SendMessageW(g_hSliderDenoise, TBM_SETPOS, TRUE, static_cast<LPARAM>(m.defaultDenoise * 100));
    EnableWindow(g_hChkControlNet, m.supportsControlNet ? TRUE : FALSE);
    if (!m.supportsControlNet) {
        SendMessageW(g_hChkControlNet, BM_SETCHECK, BST_UNCHECKED, 0);
    }
    UpdateSliderLabels();
}

// Applies the preset for the selected model and the selected VRAM tier.
static void ApplyCurrentPreset(bool logIt) {
    const int tier = static_cast<int>(SendMessageW(g_hComboVram, CB_GETCURSEL, 0, 0));
    const int idx = static_cast<int>(SendMessageW(g_hModelCombo, CB_GETCURSEL, 0, 0));
    const std::wstring modelId = (idx >= 0 && idx < static_cast<int>(g_models.size())) ? g_models[idx].id : L"";
    ApplyVramProfile(tier, modelId, logIt);
}

static void SetBusyState(bool busy) {
    g_isBusy = busy;
    EnableWindow(g_hBtnGenerate, busy ? FALSE : TRUE);
    EnableWindow(g_hBtnDownload, busy ? FALSE : TRUE);
    EnableWindow(g_hBtnCancel, busy ? TRUE : FALSE);
}

static void LayoutControls(int width, int height) {
    const int panelW = 330;
    const int logH = g_logVisible ? 150 : 0;
    const int statusH = 26;
    const int canvasX = panelW + 8;
    const int canvasW = std::max(200, width - canvasX - 8);
    const int canvasH = std::max(150, height - logH - statusH - 16);

    MoveWindow(g_hCanvas, canvasX, 8, canvasW, canvasH, TRUE);
    if (g_logVisible) {
        ShowWindow(g_hLog, SW_SHOW);
        MoveWindow(g_hLog, canvasX, canvasH + 14, canvasW, logH - 6, TRUE);
    } else {
        ShowWindow(g_hLog, SW_HIDE);
    }
    MoveWindow(g_hProgress, 8, height - statusH - 2, 220, 20, TRUE);
    MoveWindow(g_hStatus, 236, height - statusH, std::max(100, width - 244), 22, TRUE);
}

// Shows the input photo in the left panel and reports a decoding failure.
static void LoadInputImage(const std::wstring& path) {
    SetWindowTextW(g_hEditInput, path.c_str());
    if (CanvasSetInputImage(g_hCanvas, path)) {
        AppendLog(L"[UI] Loaded input image: " + path);
    } else {
        AppendLog(L"[UI ERROR] Cannot decode image: " + path);
        SetStatus(L"Cannot display the input image");
    }
}

static void OnBrowseInput() {
    wchar_t file[MAX_PATH] = {};
    OPENFILENAMEW ofn = {};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = g_hMain;
    ofn.lpstrFilter = L"Images (*.png;*.jpg;*.jpeg;*.webp;*.bmp)\0*.png;*.jpg;*.jpeg;*.webp;*.bmp\0All Files\0*.*\0";
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
    if (GetOpenFileNameW(&ofn)) {
        LoadInputImage(file);
    }
}

static void OnSaveOutput() {
    if (g_lastOutputPath.empty()) {
        MessageBoxW(g_hMain, L"No rebuilt output image available yet.", L"PhotoRegen", MB_ICONINFORMATION);
        return;
    }
    wchar_t file[MAX_PATH] = L"rebuilt_output.png";
    OPENFILENAMEW ofn = {};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = g_hMain;
    ofn.lpstrFilter = L"PNG Image (*.png)\0*.png\0";
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrDefExt = L"png";
    ofn.Flags = OFN_OVERWRITEPROMPT;
    if (GetSaveFileNameW(&ofn)) {
        if (CopyFileW(g_lastOutputPath.c_str(), file, FALSE)) {
            PostLog(L"[UI] Saved output to: " + std::wstring(file));
        } else {
            MessageBoxW(g_hMain, L"Failed to save output file.", L"PhotoRegen", MB_ICONERROR);
        }
    }
}

// Downloads the inference backend (if missing) and every file of the selected model
// (if missing). Runs in a worker thread; when generateAfter is set, Generate runs once it succeeds.
static void StartDownloadJob(bool generateAfter) {
    if (g_isBusy) return;
    int idx = static_cast<int>(SendMessageW(g_hModelCombo, CB_GETCURSEL, 0, 0));
    if (idx < 0 || idx >= static_cast<int>(g_models.size())) return;
    ModelEntry m = g_models[idx];

    g_pendingGenerate = generateAfter;
    g_cancelFlag = false;
    SetBusyState(true);
    SetStatus(L"Downloading " + m.name + L"...");

    std::thread([m]() {
        std::wstring err;
        bool ok = true;

        if (!InferenceBackendPresent(BinDir())) {
            ok = InstallInferenceBackend(
                BinDir(), TmpDir(), g_cancelFlag,
                [](const std::wstring& line) { PostLog(line); },
                [](int pct) { PostMessageW(g_hMain, WM_APP_DOWNLOAD_PROGRESS, pct, 0); },
                err);
        }

        const auto assets = m.AllAssets();
        for (size_t i = 0; ok && i < assets.size(); ++i) {
            const std::wstring target = ModelsDir() + L"\\" + assets[i].filename;
            if (FileExistsW(target)) continue;          // complete files only (downloader renames .part at the end)
            PostLog(L"[DL] " + assets[i].filename);
            ok = DownloadFileWinHttp(
                assets[i].url, target, g_cancelFlag,
                [i, n = assets.size()](uint64_t dl, uint64_t total) {
                    int pct = (total > 0) ? static_cast<int>((dl * 100) / total) : 0;
                    PostMessageW(g_hMain, WM_APP_DOWNLOAD_PROGRESS, static_cast<int>((i * 100 + pct) / n), 0);
                },
                err);
        }

        auto* res = new std::pair<bool, std::wstring>(ok, err);
        if (!PostMessageW(g_hMain, WM_APP_DOWNLOAD_DONE, 0, reinterpret_cast<LPARAM>(res))) {
            delete res;
        }
    }).detach();
}

static void OnDownloadModel() {
    StartDownloadJob(false);
}

// Post-processing options from the panel: upscale factor (1, 2 or 4) and smoothing flag.
static int GetUpscaleFactor() {
    const int sel = static_cast<int>(SendMessageW(g_hComboUpscale, CB_GETCURSEL, 0, 0));
    return sel == 1 ? 2 : (sel == 2 ? 4 : 1);
}

static bool IsSmoothChecked() {
    return SendMessageW(g_hChkSmooth, BM_GETCHECK, 0, 0) == BST_CHECKED;
}

static std::wstring NewPostOutputPath() {
    return g_exeDir + L"\\.cache\\last_output_post_" + std::to_wstring(GetTickCount64()) + L".png";
}

// Re-runs upscale/smoothing on the last rebuilt output.
static void OnPostLast() {
    if (g_isBusy) return;
    if (g_lastOutputPath.empty()) {
        MessageBoxW(g_hMain, L"No rebuilt output image available yet.", L"PhotoRegen", MB_ICONINFORMATION);
        return;
    }
    const int upscale = GetUpscaleFactor();
    const bool smooth = IsSmoothChecked();
    if (upscale <= 1 && !smooth) {
        MessageBoxW(g_hMain, L"Choose an upscale factor or enable Smooth first.", L"PhotoRegen", MB_ICONINFORMATION);
        return;
    }
    const std::wstring src = g_lastOutputPath;
    const std::wstring dst = NewPostOutputPath();
    SetBusyState(true);
    SetStatus(L"Post-processing...");
    AppendLog(L"[POST] Upscale " + std::to_wstring(upscale) + L"x" + (smooth ? L", smooth" : L"") + L": " + src);
    std::thread([src, dst, upscale, smooth]() {
        std::wstring err;
        bool ok = PostProcessImage(src, dst, upscale, smooth, err);
        auto* res = new std::pair<bool, std::wstring>(ok, ok ? dst : err);
        if (!PostMessageW(g_hMain, WM_APP_INFERENCE_DONE, 0, reinterpret_cast<LPARAM>(res))) {
            delete res;
        }
    }).detach();
}

// Copies the whole log console text to the Windows clipboard (CF_UNICODETEXT).
static void OnCopyLog() {
    if (!g_hLog) return;
    const int len = GetWindowTextLengthW(g_hLog);
    std::wstring text(static_cast<size_t>(len) + 1, L'\0');
    GetWindowTextW(g_hLog, &text[0], len + 1);
    text.resize(static_cast<size_t>(len));

    if (!OpenClipboard(g_hMain)) {
        SetStatus(L"Could not open clipboard.");
        return;
    }
    EmptyClipboard();
    const size_t bytes = (text.size() + 1) * sizeof(wchar_t);
    HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (hMem) {
        void* dst = GlobalLock(hMem);
        if (dst) {
            memcpy(dst, text.c_str(), bytes);
            GlobalUnlock(hMem);
            if (!SetClipboardData(CF_UNICODETEXT, hMem)) GlobalFree(hMem);
        } else {
            GlobalFree(hMem);
        }
    }
    CloseClipboard();
    SetStatus(L"Log copied to clipboard.");
}

static void OnGenerate() {
    if (g_isBusy) return;
    int idx = static_cast<int>(SendMessageW(g_hModelCombo, CB_GETCURSEL, 0, 0));
    if (idx < 0 || idx >= static_cast<int>(g_models.size())) return;
    ModelEntry m = g_models[idx];

    wchar_t inputBuf[MAX_PATH] = {};
    GetWindowTextW(g_hEditInput, inputBuf, MAX_PATH);
    if (wcslen(inputBuf) == 0) {
        MessageBoxW(g_hMain, L"Please select an input image first.", L"PhotoRegen", MB_ICONWARNING);
        return;
    }
    if (!FileExistsW(inputBuf)) {
        MessageBoxW(g_hMain, L"The selected input image file does not exist.", L"PhotoRegen", MB_ICONWARNING);
        return;
    }

    // Missing backend or model files: fetch them automatically, then generate.
    if (!InferenceBackendPresent(BinDir()) || !ModelFilesPresent(m, ModelsDir())) {
        AppendLog(L"[UI] Missing files detected - downloading before generation.");
        StartDownloadJob(true);
        return;
    }

    InferenceParams p;
    p.sdExePath = BinDir() + L"\\sd.exe";
    p.modelPath = ModelsDir() + L"\\" + m.filename;
    if (!m.vae.empty())   p.vaePath = ModelsDir() + L"\\" + m.vae.filename;
    if (!m.clipL.empty()) p.clipLPath = ModelsDir() + L"\\" + m.clipL.filename;
    if (!m.t5xxl.empty()) p.t5xxlPath = ModelsDir() + L"\\" + m.t5xxl.filename;
    if (!m.llm.empty())   p.llmPath = ModelsDir() + L"\\" + m.llm.filename;
    p.inputImagePath = inputBuf;
    std::wstring cacheDir = g_exeDir + L"\\.cache";
    CreateDirectoryW(cacheDir.c_str(), nullptr);
    p.outputImagePath = cacheDir + L"\\last_output.png";

    wchar_t posBuf[1024] = {}, negBuf[1024] = {}, tmpBuf[64] = {};
    GetWindowTextW(g_hEditPos, posBuf, 1024);
    GetWindowTextW(g_hEditNeg, negBuf, 1024);
    p.positivePrompt = posBuf;
    p.negativePrompt = negBuf;

    p.denoiseStrength = SendMessageW(g_hSliderDenoise, TBM_GETPOS, 0, 0) / 100.0;
    GetWindowTextW(g_hEditSteps, tmpBuf, 64);
    p.steps = std::max(1, _wtoi(tmpBuf));
    GetWindowTextW(g_hEditCfg, tmpBuf, 64);
    for (wchar_t* ch = tmpBuf; *ch; ++ch) {
        if (*ch == L',') *ch = L'.';
    }
    p.cfgScale = _wtof(tmpBuf);
    GetWindowTextW(g_hEditSeed, tmpBuf, 64);
    p.seed = _wtoi64(tmpBuf);

    p.useControlNet = (SendMessageW(g_hChkControlNet, BM_GETCHECK, 0, 0) == BST_CHECKED);
    p.controlNetStrength = SendMessageW(g_hSliderControlNet, TBM_GETPOS, 0, 0) / 100.0;
    p.vaeTiling = (SendMessageW(g_hChkVaeTiling, BM_GETCHECK, 0, 0) == BST_CHECKED);
    p.clipOnCpu = (SendMessageW(g_hChkClipCpu, BM_GETCHECK, 0, 0) == BST_CHECKED);
    p.offloadToCpu = (SendMessageW(g_hChkOffloadCpu, BM_GETCHECK, 0, 0) == BST_CHECKED);

    const int vramTier = static_cast<int>(SendMessageW(g_hComboVram, CB_GETCURSEL, 0, 0));
    const Preset vramPreset = PresetFor(m.id, vramTier);
    p.flashAttn = vramPreset.flashAttn;
    p.vaeOnCpu = vramPreset.vaeOnCpu;
    p.useMmap = vramPreset.useMmap;
    p.reserveFreeVram = vramPreset.reserveVram;

    {
        // Explicit confirmation in the log that this run is image-to-image from the input photo.
        WIN32_FILE_ATTRIBUTE_DATA fad = {};
        std::wstring sizeTxt = L"missing";
        if (GetFileAttributesExW(p.inputImagePath.c_str(), GetFileExInfoStandard, &fad)) {
            ULONGLONG bytes = (static_cast<ULONGLONG>(fad.nFileSizeHigh) << 32) | fad.nFileSizeLow;
            sizeTxt = std::to_wstring(bytes / 1024) + L" KB";
        }
        std::wostringstream ss;
        ss << std::fixed << std::setprecision(2) << p.denoiseStrength;
        AppendLog(L"[IMG2IMG] Init image (-i): " + p.inputImagePath + L" (" + sizeTxt +
                  L"), denoise/strength=" + ss.str() + L", steps=" + std::to_wstring(p.steps) +
                  L" -> output will be derived from this photo");
    }

    g_cancelFlag = false;
    SetBusyState(true);
    SendMessageW(g_hProgress, PBM_SETPOS, 0, 0);
    SetStatus(L"Running AI rebuild...");

    const int upscale = GetUpscaleFactor();
    const bool smooth = IsSmoothChecked();

    std::thread([p, upscale, smooth]() {
        std::wstring err;
        bool ok = RunInferenceSubprocess(
            p,
            g_cancelFlag,
            [](const std::wstring& line) { PostLog(line); },
            [](int pct) { PostMessageW(g_hMain, WM_APP_PROGRESS, pct, 0); },
            err
        );
        std::wstring resultPath = p.outputImagePath;
        if (ok && (upscale > 1 || smooth)) {
            PostLog(L"[POST] Upscale " + std::to_wstring(upscale) + L"x" + (smooth ? L", smooth" : L""));
            const std::wstring postPath = NewPostOutputPath();
            std::wstring postErr;
            if (PostProcessImage(p.outputImagePath, postPath, upscale, smooth, postErr)) {
                resultPath = postPath;
            } else {
                ok = false;
                err = postErr;
            }
        }
        auto* res = new std::pair<bool, std::wstring>(ok, ok ? resultPath : err);
        if (!PostMessageW(g_hMain, WM_APP_INFERENCE_DONE, 0, reinterpret_cast<LPARAM>(res))) {
            delete res;
        }
    }).detach();
}

static void CreateUI(HWND hwnd) {
    HFONT hFont = static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));
    auto makeCtrl = [&](const wchar_t* cls, const wchar_t* text, DWORD style, int x, int y, int w, int h, int id) -> HWND {
        HWND c = CreateWindowExW(0, cls, text, WS_CHILD | WS_VISIBLE | style, x, y, w, h, hwnd,
                                 reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), g_hInst, nullptr);
        SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(hFont), TRUE);
        return c;
    };

    int y = 10;
    makeCtrl(L"STATIC", L"Model:", 0, 10, y, 310, 18, 0); y += 20;
    g_hModelCombo = makeCtrl(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL, 10, y, 225, 200, IDC_MODEL_COMBO);
    g_hBtnDownload = makeCtrl(L"BUTTON", L"Download", 0, 240, y, 80, 24, IDC_BTN_DOWNLOAD_MODEL); y += 32;

    makeCtrl(L"STATIC", L"Input Image (or Drag & Drop):", 0, 10, y, 310, 18, 0); y += 20;
    g_hEditInput = makeCtrl(L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL, 10, y, 235, 22, IDC_EDIT_INPUT_PATH);
    makeCtrl(L"BUTTON", L"Browse...", 0, 250, y, 70, 22, IDC_BTN_BROWSE_INPUT); y += 30;

    makeCtrl(L"STATIC", L"Positive Prompt:", 0, 10, y, 310, 18, 0); y += 20;
    g_hEditPos = makeCtrl(L"EDIT", L"faithful restoration of the input photo, same subject and composition, sharp focus, photorealistic", WS_BORDER | ES_MULTILINE | ES_AUTOVSCROLL, 10, y, 310, 52, IDC_EDIT_POS_PROMPT); y += 58;

    makeCtrl(L"STATIC", L"Negative Prompt:", 0, 10, y, 310, 18, 0); y += 20;
    g_hEditNeg = makeCtrl(L"EDIT", L"blurry, lowres, artifacts, noise, deformed", WS_BORDER | ES_MULTILINE | ES_AUTOVSCROLL, 10, y, 310, 42, IDC_EDIT_NEG_PROMPT); y += 50;

    g_hLblDenoise = makeCtrl(L"STATIC", L"Denoise: 0.35", 0, 10, y, 150, 18, IDC_LBL_DENOISE); y += 18;
    g_hSliderDenoise = makeCtrl(TRACKBAR_CLASSW, L"", TBS_HORZ | TBS_NOTICKS, 10, y, 310, 24, IDC_SLIDER_DENOISE);
    SendMessageW(g_hSliderDenoise, TBM_SETRANGE, TRUE, MAKELPARAM(0, 100));
    SendMessageW(g_hSliderDenoise, TBM_SETPOS, TRUE, 35); y += 28;

    makeCtrl(L"STATIC", L"Steps:", 0, 10, y, 45, 18, 0);
    g_hEditSteps = makeCtrl(L"EDIT", L"20", WS_BORDER | ES_NUMBER, 55, y - 2, 45, 22, IDC_EDIT_STEPS);
    makeCtrl(L"STATIC", L"CFG:", 0, 110, y, 35, 18, 0);
    g_hEditCfg = makeCtrl(L"EDIT", L"1.0", WS_BORDER, 145, y - 2, 45, 22, IDC_EDIT_CFG);
    makeCtrl(L"STATIC", L"Seed:", 0, 198, y, 35, 18, 0);
    g_hEditSeed = makeCtrl(L"EDIT", L"-1", WS_BORDER, 235, y - 2, 55, 22, IDC_EDIT_SEED);
    makeCtrl(L"BUTTON", L"R", 0, 294, y - 2, 26, 22, IDC_BTN_RANDOM_SEED); y += 30;

    g_hChkControlNet = makeCtrl(L"BUTTON", L"Use ControlNet Tile/Depth", BS_AUTOCHECKBOX, 10, y, 180, 20, IDC_CHK_CONTROLNET);
    g_hLblControlNet = makeCtrl(L"STATIC", L"ControlNet: 0.50", 0, 200, y + 2, 120, 18, IDC_LBL_CONTROLNET); y += 22;
    g_hSliderControlNet = makeCtrl(TRACKBAR_CLASSW, L"", TBS_HORZ | TBS_NOTICKS, 10, y, 310, 24, IDC_SLIDER_CONTROLNET);
    SendMessageW(g_hSliderControlNet, TBM_SETRANGE, TRUE, MAKELPARAM(0, 100));
    SendMessageW(g_hSliderControlNet, TBM_SETPOS, TRUE, 50); y += 28;

    makeCtrl(L"STATIC", L"VRAM Profile (optimizations):", 0, 10, y, 310, 18, 0); y += 20;
    g_hComboVram = makeCtrl(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL, 10, y, 310, 200, IDC_COMBO_VRAM_PROFILE);
    for (int i = 0; i < kVramTierCount; ++i) {
        SendMessageW(g_hComboVram, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(kVramTierLabels[i]));
    }
    y += 28;
    g_hChkVaeTiling = makeCtrl(L"BUTTON", L"--vae-tiling", BS_AUTOCHECKBOX, 10, y, 100, 20, IDC_CHK_VAE_TILING);
    g_hChkClipCpu = makeCtrl(L"BUTTON", L"--backend te=cpu", BS_AUTOCHECKBOX, 115, y, 100, 20, IDC_CHK_CLIP_CPU);
    g_hChkOffloadCpu = makeCtrl(L"BUTTON", L"--offload-to-cpu", BS_AUTOCHECKBOX, 220, y, 105, 20, IDC_CHK_OFFLOAD_CPU); y += 28;

    g_hBtnGenerate = makeCtrl(L"BUTTON", L"Generate / Rebuild", BS_OWNERDRAW, 10, y, 150, 30, IDC_BTN_GENERATE);
    g_hBtnCancel = makeCtrl(L"BUTTON", L"Cancel", 0, 168, y, 70, 30, IDC_BTN_CANCEL);
    EnableWindow(g_hBtnCancel, FALSE);
    g_hBtnSave = makeCtrl(L"BUTTON", L"Save...", BS_OWNERDRAW, 244, y, 76, 30, IDC_BTN_SAVE_OUTPUT); y += 36;

    makeCtrl(L"BUTTON", L"Toggle Split/Side View", 0, 10, y, 150, 26, IDC_BTN_TOGGLE_VIEW);
    makeCtrl(L"BUTTON", L"Toggle Log Console", 0, 168, y, 152, 26, IDC_BTN_TOGGLE_LOG);
    makeCtrl(L"BUTTON", L"Copy Log", 0, 10, y + 32, 150, 26, IDC_BTN_COPY_LOG);

    g_hComboUpscale = makeCtrl(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL, 10, y + 64, 120, 200, IDC_COMBO_UPSCALE);
    SendMessageW(g_hComboUpscale, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"No upscale"));
    SendMessageW(g_hComboUpscale, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Upscale 2x"));
    SendMessageW(g_hComboUpscale, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Upscale 4x"));
    SendMessageW(g_hComboUpscale, CB_SETCURSEL, 0, 0);
    g_hChkSmooth = makeCtrl(L"BUTTON", L"Smooth", BS_AUTOCHECKBOX, 140, y + 66, 80, 20, IDC_CHK_SMOOTH);
    makeCtrl(L"BUTTON", L"Apply to last output", 0, 10, y + 96, 210, 26, IDC_BTN_POST_LAST);

    g_hCanvas = CreateImageCanvas(hwnd, IDC_CANVAS_PANEL, 338, 8, 600, 480);
    g_hLog = makeCtrl(L"EDIT", L"", WS_BORDER | WS_VSCROLL | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL, 338, 496, 600, 140, IDC_LOG_EDIT);
    SendMessageW(g_hLog, EM_SETLIMITTEXT, 0, 0);
    g_hProgress = makeCtrl(PROGRESS_CLASSW, L"", 0, 8, 640, 220, 20, IDC_PROGRESS_BAR);
    SendMessageW(g_hProgress, PBM_SETRANGE, 0, MAKELPARAM(0, 100));
    // Themed progress bars ignore PBM_SETBARCOLOR, so disable the theme for this control.
    SetWindowTheme(g_hProgress, L"", L"");
    SendMessageW(g_hProgress, PBM_SETBARCOLOR, 0, RGB(205, 45, 45)); // same red as Generate
    g_hStatus = makeCtrl(L"STATIC", L"Ready", 0, 236, 642, 400, 20, IDC_STATUS_TEXT);
}

static LRESULT CALLBACK MainWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_CREATE: {
        BOOL dark = TRUE;
        DwmSetWindowAttribute(hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
        DragAcceptFiles(hwnd, TRUE);
        CreateUI(hwnd);

        g_gpu = DetectPrimaryGpu();
        std::wostringstream gs;
        gs << L"[GPU] " << g_gpu.name << L" (" << std::fixed << std::setprecision(2) << g_gpu.vramGB << L" GB VRAM)";
        AppendLog(gs.str());

        // Pick the tier matching the detected VRAM; fall back to 6 GB if detection failed.
        const int autoTier = g_gpu.detected ? VramTierForGb(g_gpu.vramGB) : kVramTierDefault;
        SendMessageW(g_hComboVram, CB_SETCURSEL, autoTier, 0);
        AppendLog(std::wstring(L"[VRAM] Auto-selected tier: ") + kVramTierLabels[autoTier] +
                  (g_gpu.detected ? L"" : L" (GPU not detected, default)"));

        RefreshModels();
        ApplySelectedModelDefaults();
        ApplyCurrentPreset(true);
        return 0;
    }
    case WM_SIZE: {
        LayoutControls(LOWORD(lParam), HIWORD(lParam));
        return 0;
    }
    case WM_HSCROLL: {
        UpdateSliderLabels();
        return 0;
    }
    case WM_DROPFILES: {
        HDROP hDrop = reinterpret_cast<HDROP>(wParam);
        wchar_t path[MAX_PATH] = {};
        if (DragQueryFileW(hDrop, 0, path, MAX_PATH)) {
            LoadInputImage(path);
        }
        DragFinish(hDrop);
        return 0;
    }
    case WM_COMMAND: {
        int id = LOWORD(wParam);
        int code = HIWORD(wParam);
        if (id == IDC_MODEL_COMBO && code == CBN_SELCHANGE) {
            ApplySelectedModelDefaults();
            ApplyCurrentPreset(true);
        } else if (id == IDC_COMBO_VRAM_PROFILE && code == CBN_SELCHANGE) {
            ApplyCurrentPreset(true);
        } else if (id == IDC_BTN_BROWSE_INPUT) {
            OnBrowseInput();
        } else if (id == IDC_BTN_RANDOM_SEED) {
            std::random_device rd;
            std::mt19937_64 gen(rd());
            int64_t s = static_cast<int64_t>(gen() % 2147483647ULL);
            SetWindowTextW(g_hEditSeed, std::to_wstring(s).c_str());
        } else if (id == IDC_BTN_DOWNLOAD_MODEL) {
            OnDownloadModel();
        } else if (id == IDC_BTN_GENERATE) {
            OnGenerate();
        } else if (id == IDC_BTN_CANCEL) {
            g_cancelFlag = true;
            SetStatus(L"Cancelling...");
        } else if (id == IDC_BTN_SAVE_OUTPUT) {
            OnSaveOutput();
        } else if (id == IDC_BTN_TOGGLE_VIEW) {
            CanvasToggleViewMode(g_hCanvas);
        } else if (id == IDC_BTN_COPY_LOG) {
            OnCopyLog();
        } else if (id == IDC_BTN_POST_LAST) {
            OnPostLast();
        } else if (id == IDC_BTN_TOGGLE_LOG) {
            g_logVisible = !g_logVisible;
            RECT rc;
            GetClientRect(hwnd, &rc);
            LayoutControls(rc.right - rc.left, rc.bottom - rc.top);
        }
        return 0;
    }
    case WM_APP_LOG: {
        auto* p = reinterpret_cast<std::wstring*>(lParam);
        if (p) {
            AppendLog(*p);
            delete p;
        }
        return 0;
    }
    case WM_APP_PROGRESS:
    case WM_APP_DOWNLOAD_PROGRESS: {
        SendMessageW(g_hProgress, PBM_SETPOS, wParam, 0);
        return 0;
    }
    case WM_APP_DOWNLOAD_DONE: {
        auto* res = reinterpret_cast<std::pair<bool, std::wstring>*>(lParam);
        const bool wantGenerate = g_pendingGenerate;
        g_pendingGenerate = false;
        SetBusyState(false);
        if (res) {
            if (res->first) {
                AppendLog(L"[DL] All files are present.");
                SetStatus(L"Download complete");
                RefreshModels();
                delete res;
                if (wantGenerate) OnGenerate();
            } else {
                AppendLog(L"[DL ERROR] " + res->second);
                SetStatus(L"Download failed");
                delete res;
            }
        }
        return 0;
    }
    case WM_APP_INFERENCE_DONE: {
        auto* res = reinterpret_cast<std::pair<bool, std::wstring>*>(lParam);
        SetBusyState(false);
        if (res) {
            if (res->first) {
                g_lastOutputPath = res->second;
                CanvasSetOutputImage(g_hCanvas, g_lastOutputPath);
                AppendLog(L"[DONE] Rebuild complete: " + g_lastOutputPath);
                SetStatus(L"Rebuild complete");
            } else {
                AppendLog(L"[ERROR] " + res->second);
                SetStatus(L"Rebuild failed");
            }
            delete res;
        }
        return 0;
    }
    case WM_DRAWITEM: {
        // Owner-drawn buttons: Generate = red, Save = blue (gray when disabled).
        auto* dis = reinterpret_cast<DRAWITEMSTRUCT*>(lParam);
        if (dis->CtlType != ODT_BUTTON ||
            (dis->CtlID != IDC_BTN_GENERATE && dis->CtlID != IDC_BTN_SAVE_OUTPUT)) {
            break;
        }
        const bool disabled = (dis->itemState & ODS_DISABLED) != 0;
        const bool pressed = (dis->itemState & ODS_SELECTED) != 0;
        COLORREF bg;
        if (disabled) {
            bg = RGB(80, 80, 84);
        } else if (dis->CtlID == IDC_BTN_GENERATE) {
            bg = pressed ? RGB(150, 25, 25) : RGB(205, 45, 45);
        } else {
            bg = pressed ? RGB(25, 70, 150) : RGB(45, 110, 215);
        }
        HBRUSH brush = CreateSolidBrush(bg);
        FillRect(dis->hDC, &dis->rcItem, brush);
        DeleteObject(brush);

        wchar_t text[64] = {};
        GetWindowTextW(dis->hwndItem, text, 64);
        SetBkMode(dis->hDC, TRANSPARENT);
        SetTextColor(dis->hDC, disabled ? RGB(160, 160, 160) : RGB(255, 255, 255));
        HFONT font = reinterpret_cast<HFONT>(SendMessageW(dis->hwndItem, WM_GETFONT, 0, 0));
        // The red Generate button uses a bold variant of its font.
        HFONT boldFont = nullptr;
        LOGFONTW lf = {};
        if (dis->CtlID == IDC_BTN_GENERATE && GetObjectW(font, sizeof(lf), &lf)) {
            lf.lfWeight = FW_BOLD;
            boldFont = CreateFontIndirectW(&lf);
        }
        HFONT oldFont = static_cast<HFONT>(SelectObject(dis->hDC, boldFont ? boldFont : font));
        RECT textRc = dis->rcItem;
        DrawTextW(dis->hDC, text, -1, &textRc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        SelectObject(dis->hDC, oldFont);
        if (boldFont) DeleteObject(boldFont);
        if (dis->itemState & ODS_FOCUS) {
            RECT focusRc = dis->rcItem;
            InflateRect(&focusRc, -4, -4);
            DrawFocusRect(dis->hDC, &focusRc);
        }
        return TRUE;
    }
    case WM_DESTROY:
        g_cancelFlag = true;
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, PWSTR, int nCmdShow) {
    g_hInst = hInstance;
    g_exeDir = GetExeDir();

    INITCOMMONCONTROLSEX icc = {sizeof(icc), ICC_WIN95_CLASSES | ICC_BAR_CLASSES};
    InitCommonControlsEx(&icc);

    GdiplusStartupInput gdiInput;
    ULONG_PTR gdiToken = 0;
    GdiplusStartup(&gdiToken, &gdiInput, nullptr);

    RegisterImageCanvasClass(hInstance);

    WNDCLASSW wc = {};
    wc.lpfnWndProc = MainWndProc;
    wc.hInstance = hInstance;
    wc.hIcon = LoadIconW(hInstance, MAKEINTRESOURCEW(IDI_APP_ICON));
    wc.lpszClassName = L"PhotoRegenMainWnd";
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    RegisterClassW(&wc);

    g_hMain = CreateWindowExW(
        0,
        L"PhotoRegenMainWnd",
        L"PhotoRegen - Local AI Image Rebuild",
        WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
        CW_USEDEFAULT, CW_USEDEFAULT, 1180, 740,
        nullptr, nullptr, hInstance, nullptr
    );

    ShowWindow(g_hMain, nCmdShow);
    UpdateWindow(g_hMain);

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    GdiplusShutdown(gdiToken);
    return static_cast<int>(msg.wParam);
}
