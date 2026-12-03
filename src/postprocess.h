#pragma once
#include <string>

// Post-processing of a finished rebuild: optional upscale (1 = none, 2, 4)
// and optional smoothing (3x3 Gaussian blended 50% with the original).
// Runs on the CPU with GDI+ only, so it needs no extra downloads.
bool PostProcessImage(
    const std::wstring& inPath,
    const std::wstring& outPath,
    int upscale,
    bool smooth,
    std::wstring& outError
);
