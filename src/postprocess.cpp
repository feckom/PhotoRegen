#include "postprocess.h"
#include <windows.h>
#include <gdiplus.h>
#include <vector>
#include <memory>
#include <algorithm>
#include <cstring>

using namespace Gdiplus;

static bool GetPngEncoder(CLSID* clsid) {
    UINT num = 0, size = 0;
    if (GetImageEncodersSize(&num, &size) != Ok || size == 0) return false;
    std::vector<BYTE> buf(size);
    auto* info = reinterpret_cast<ImageCodecInfo*>(buf.data());
    if (GetImageEncoders(num, size, info) != Ok) return false;
    for (UINT i = 0; i < num; ++i) {
        if (wcscmp(info[i].MimeType, L"image/png") == 0) {
            *clsid = info[i].Clsid;
            return true;
        }
    }
    return false;
}

// 3x3 Gaussian kernel [1 2 1; 2 4 2; 1 2 1] / 16, blended 50% with the original pixels.
static void SmoothInPlace(Bitmap& bmp) {
    const int w = static_cast<int>(bmp.GetWidth());
    const int h = static_cast<int>(bmp.GetHeight());
    if (w < 3 || h < 3) return;

    BitmapData data = {};
    Rect rect(0, 0, w, h);
    if (bmp.LockBits(&rect, ImageLockModeRead | ImageLockModeWrite, PixelFormat32bppARGB, &data) != Ok) return;

    const int stride = data.Stride;
    if (stride <= 0) {
        bmp.UnlockBits(&data);
        return;
    }
    std::vector<BYTE> src(static_cast<size_t>(stride) * h);
    auto* base = static_cast<BYTE*>(data.Scan0);
    for (int y = 0; y < h; ++y) {
        std::memcpy(&src[static_cast<size_t>(y) * stride], base + static_cast<size_t>(y) * stride, static_cast<size_t>(w) * 4);
    }

    static const int k[3][3] = { {1, 2, 1}, {2, 4, 2}, {1, 2, 1} };
    for (int y = 1; y < h - 1; ++y) {
        for (int x = 1; x < w - 1; ++x) {
            BYTE* dst = base + static_cast<size_t>(y) * stride + static_cast<size_t>(x) * 4;
            for (int c = 0; c < 4; ++c) {
                int sum = 0;
                for (int dy = -1; dy <= 1; ++dy) {
                    for (int dx = -1; dx <= 1; ++dx) {
                        sum += k[dy + 1][dx + 1] *
                               src[static_cast<size_t>(y + dy) * stride + static_cast<size_t>(x + dx) * 4 + c];
                    }
                }
                const int blurred = sum / 16;
                const int orig = src[static_cast<size_t>(y) * stride + static_cast<size_t>(x) * 4 + c];
                dst[c] = static_cast<BYTE>(std::clamp((orig + blurred) / 2, 0, 255));
            }
        }
    }
    bmp.UnlockBits(&data);
}

bool PostProcessImage(
    const std::wstring& inPath,
    const std::wstring& outPath,
    int upscale,
    bool smooth,
    std::wstring& outError
) {
    CLSID pngClsid;
    if (!GetPngEncoder(&pngClsid)) {
        outError = L"PNG encoder not available.";
        return false;
    }

    // Decode into a 32bpp ARGB copy; the source handle is released at the end of this block.
    std::unique_ptr<Bitmap> work;
    {
        Bitmap src(inPath.c_str());
        if (src.GetLastStatus() != Ok || src.GetWidth() == 0 || src.GetHeight() == 0) {
            outError = L"Cannot read image: " + inPath;
            return false;
        }
        const int w = static_cast<int>(src.GetWidth());
        const int h = static_cast<int>(src.GetHeight());
        work = std::make_unique<Bitmap>(w, h, PixelFormat32bppARGB);
        if (work->GetLastStatus() != Ok) {
            outError = L"Not enough memory to decode image.";
            return false;
        }
        Graphics g(work.get());
        g.DrawImage(&src, 0, 0, w, h);
    }

    if (upscale > 1) {
        const int f = upscale;
        const int w = static_cast<int>(work->GetWidth()) * f;
        const int h = static_cast<int>(work->GetHeight()) * f;
        auto scaled = std::make_unique<Bitmap>(w, h, PixelFormat32bppARGB);
        if (scaled->GetLastStatus() != Ok) {
            outError = L"Not enough memory for " + std::to_wstring(f) + L"x upscale.";
            return false;
        }
        Graphics g(scaled.get());
        g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
        g.SetPixelOffsetMode(PixelOffsetModeHighQuality);
        g.SetSmoothingMode(SmoothingModeHighQuality);
        g.DrawImage(work.get(), 0, 0, w, h);
        work = std::move(scaled);
    }

    if (smooth) SmoothInPlace(*work);

    if (work->Save(outPath.c_str(), &pngClsid, nullptr) != Ok) {
        outError = L"Cannot save image: " + outPath;
        return false;
    }
    return true;
}
