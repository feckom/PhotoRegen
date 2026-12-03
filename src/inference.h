#pragma once
#include <string>
#include <functional>
#include <atomic>

struct InferenceParams {
    std::wstring sdExePath;
    std::wstring modelPath;          // main model (checkpoint, or diffusion-only GGUF for Flux)
    std::wstring vaePath;            // empty = use model's built-in VAE
    std::wstring clipLPath;          // empty = not used
    std::wstring t5xxlPath;          // empty = not used
    std::wstring llmPath;            // empty = not used (Z-Image Qwen3 text encoder)
    std::wstring inputImagePath;
    std::wstring outputImagePath;
    std::wstring positivePrompt;
    std::wstring negativePrompt;
    double denoiseStrength = 0.35;
    std::wstring samplingMethod = L"euler"; // deterministic; euler_a adds noise each step
    int steps = 20;
    double cfgScale = 1.0;
    int64_t seed = -1;
    bool useControlNet = false;
    double controlNetStrength = 0.5;
    bool vaeTiling = true;
    bool clipOnCpu = true;
    bool offloadToCpu = true;
    bool flashAttn = true;
    bool vaeOnCpu = false;
    bool useMmap = true;
    bool reserveFreeVram = true; // --max-vram -1 (reserve 1 GiB for OS/DWM on low-VRAM GPUs)
};

bool RunInferenceSubprocess(
    const InferenceParams& params,
    std::atomic<bool>& cancelFlag,
    std::function<void(const std::wstring& line)> onLog,
    std::function<void(int percent)> onProgress,
    std::wstring& outError
);
