#pragma once
#include <cstdint>
#include <string>
#include <vector>

// One file that belongs to a model (main weights or a companion such as VAE / text encoder).
struct ModelAsset {
    std::wstring filename;
    std::wstring url;
    bool empty() const { return filename.empty(); }
};

struct ModelEntry {
    std::wstring id;
    std::wstring name;
    ModelAsset main;                 // filename + url of the main weights
    std::wstring filename;           // == main.filename (kept for existing call sites)
    bool supportsControlNet = false;
    int defaultSteps = 20;
    double defaultCfg = 1.0;
    double defaultDenoise = 0.35;

    // Companion files for split-component models. Empty = not used by this model.
    ModelAsset vae;                  // --vae
    ModelAsset clipL;                // --clip_l   (Flux)
    ModelAsset t5xxl;                // --t5xxl    (Flux)
    ModelAsset llm;                  // --llm      (Z-Image: Qwen3)

    bool isDownloaded = false;       // main file + all companions present

    bool IsSplit() const { return !vae.empty() || !llm.empty(); }

    // Main file followed by all non-empty companions.
    std::vector<ModelAsset> AllAssets() const {
        std::vector<ModelAsset> out{ main };
        for (const ModelAsset* a : { &vae, &clipL, &t5xxl, &llm }) {
            if (!a->empty()) out.push_back(*a);
        }
        return out;
    }
};

std::vector<ModelEntry> LoadModelManifest(const std::wstring& manifestPath, const std::wstring& modelsDir);

// True when every file of the model (main + companions) exists in modelsDir.
bool ModelFilesPresent(const ModelEntry& m, const std::wstring& modelsDir);
