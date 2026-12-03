#include "image_canvas.h"
#include <gdiplus.h>
#include <memory>
#include <algorithm>

using namespace Gdiplus;

struct CanvasState {
    std::unique_ptr<Image> inputImg;
    std::unique_ptr<Image> outputImg;
    CanvasViewMode mode = CanvasViewMode::SideBySide;
    float splitRatio = 0.5f;
    bool draggingSplit = false;
    float zoom = 1.0f;
    POINT panOffset = {0, 0};
    bool panning = false;
    POINT lastMouse = {0, 0};
};

static const wchar_t* CANVAS_CLASS = L"PhotoRegenImageCanvas";

static void DrawFitImage(Graphics& g, Image* img, const RectF& targetRect, float zoom, POINT pan) {
    if (!img) return;
    UINT iw = img->GetWidth();
    UINT ih = img->GetHeight();
    if (iw == 0 || ih == 0) return;

    float scaleX = targetRect.Width / static_cast<float>(iw);
    float scaleY = targetRect.Height / static_cast<float>(ih);
    float scale = std::min(scaleX, scaleY) * zoom;

    float dw = iw * scale;
    float dh = ih * scale;
    float dx = targetRect.X + (targetRect.Width - dw) * 0.5f + static_cast<float>(pan.x);
    float dy = targetRect.Y + (targetRect.Height - dh) * 0.5f + static_cast<float>(pan.y);

    // Bilinear is fast and stable for large photos; bicubic on big downscales can produce broken tiles.
    g.SetInterpolationMode(InterpolationModeHighQualityBilinear);
    g.DrawImage(img, dx, dy, dw, dh);
}

static LRESULT CALLBACK CanvasWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    CanvasState* st = reinterpret_cast<CanvasState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));

    switch (msg) {
    case WM_CREATE: {
        st = new CanvasState();
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(st));
        return 0;
    }
    case WM_DESTROY: {
        delete st;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc;
        GetClientRect(hwnd, &rc);
        int w = rc.right - rc.left;
        int h = rc.bottom - rc.top;

        Bitmap backBuffer(w, h, PixelFormat32bppPARGB);
        Graphics g(&backBuffer);
        g.Clear(Color(255, 24, 24, 28));

        FontFamily fontFamily(L"Segoe UI");
        Font font(&fontFamily, 12, FontStyleRegular, UnitPixel);
        SolidBrush textBrush(Color(200, 210, 215, 225));
        SolidBrush badgeBg(Color(160, 15, 15, 18));

        // Two panels are the default view, also before any image is loaded.
        if (st->mode == CanvasViewMode::SideBySide || (!st->inputImg && !st->outputImg)) {
            float halfW = w * 0.5f;
            RectF leftRect(4.0f, 4.0f, halfW - 8.0f, static_cast<float>(h) - 8.0f);
            RectF rightRect(halfW + 4.0f, 4.0f, halfW - 8.0f, static_cast<float>(h) - 8.0f);

            g.SetClip(leftRect);
            DrawFitImage(g, st->inputImg.get(), leftRect, st->zoom, st->panOffset);
            g.ResetClip();

            g.SetClip(rightRect);
            DrawFitImage(g, st->outputImg.get(), rightRect, st->zoom, st->panOffset);
            g.ResetClip();

            StringFormat fmt;
            fmt.SetAlignment(StringAlignmentCenter);
            fmt.SetLineAlignment(StringAlignmentCenter);
            if (!st->inputImg) {
                g.DrawString(L"Drop an image here or click Browse...", -1, &font, leftRect, &fmt, &textBrush);
            }
            if (!st->outputImg) {
                g.DrawString(L"The generated image will appear here", -1, &font, rightRect, &fmt, &textBrush);
            }

            Pen divPen(Color(255, 60, 62, 70), 1.0f);
            g.DrawLine(&divPen, halfW, 0.0f, halfW, static_cast<float>(h));

            g.FillRectangle(&badgeBg, 10.0f, 10.0f, 110.0f, 22.0f);
            g.DrawString(L"Original Input", -1, &font, PointF(16.0f, 13.0f), &textBrush);

            g.FillRectangle(&badgeBg, halfW + 10.0f, 10.0f, 115.0f, 22.0f);
            g.DrawString(L"Rebuilt Output", -1, &font, PointF(halfW + 16.0f, 13.0f), &textBrush);
        } else {
            RectF fullRect(4.0f, 4.0f, static_cast<float>(w) - 8.0f, static_cast<float>(h) - 8.0f);
            float splitX = w * st->splitRatio;

            RectF leftClip(0.0f, 0.0f, splitX, static_cast<float>(h));
            g.SetClip(leftClip);
            DrawFitImage(g, st->inputImg.get(), fullRect, st->zoom, st->panOffset);
            g.ResetClip();

            RectF rightClip(splitX, 0.0f, static_cast<float>(w) - splitX, static_cast<float>(h));
            g.SetClip(rightClip);
            DrawFitImage(g, st->outputImg ? st->outputImg.get() : st->inputImg.get(), fullRect, st->zoom, st->panOffset);
            g.ResetClip();

            Pen splitPen(Color(255, 0, 160, 255), 2.0f);
            g.DrawLine(&splitPen, splitX, 0.0f, splitX, static_cast<float>(h));

            g.FillRectangle(&badgeBg, 10.0f, 10.0f, 110.0f, 22.0f);
            g.DrawString(L"Original Input", -1, &font, PointF(16.0f, 13.0f), &textBrush);
            g.FillRectangle(&badgeBg, static_cast<float>(w) - 125.0f, 10.0f, 115.0f, 22.0f);
            g.DrawString(L"Rebuilt Output", -1, &font, PointF(static_cast<float>(w) - 119.0f, 13.0f), &textBrush);
        }

        Graphics screenG(hdc);
        screenG.DrawImage(&backBuffer, 0, 0);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_LBUTTONDOWN: {
        int x = LOWORD(lParam);
        int y = HIWORD(lParam);
        RECT rc;
        GetClientRect(hwnd, &rc);
        if (st->mode == CanvasViewMode::SplitSlider) {
            float splitX = (rc.right - rc.left) * st->splitRatio;
            if (std::abs(x - splitX) < 12.0f) {
                st->draggingSplit = true;
                SetCapture(hwnd);
                return 0;
            }
        }
        st->panning = true;
        st->lastMouse = {x, y};
        SetCapture(hwnd);
        return 0;
    }
    case WM_MOUSEMOVE: {
        int x = static_cast<short>(LOWORD(lParam));
        int y = static_cast<short>(HIWORD(lParam));
        if (st->draggingSplit) {
            RECT rc;
            GetClientRect(hwnd, &rc);
            int w = std::max(1, static_cast<int>(rc.right - rc.left));
            st->splitRatio = std::clamp(static_cast<float>(x) / static_cast<float>(w), 0.05f, 0.95f);
            InvalidateRect(hwnd, nullptr, FALSE);
        } else if (st->panning) {
            st->panOffset.x += (x - st->lastMouse.x);
            st->panOffset.y += (y - st->lastMouse.y);
            st->lastMouse = {x, y};
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    }
    case WM_LBUTTONUP: {
        st->draggingSplit = false;
        st->panning = false;
        ReleaseCapture();
        return 0;
    }
    case WM_MOUSEWHEEL: {
        short delta = GET_WHEEL_DELTA_WPARAM(wParam);
        float factor = (delta > 0) ? 1.1f : 0.9f;
        st->zoom = std::clamp(st->zoom * factor, 0.25f, 8.0f);
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }
    case WM_RBUTTONDBLCLK: {
        st->zoom = 1.0f;
        st->panOffset = {0, 0};
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void RegisterImageCanvasClass(HINSTANCE hInstance) {
    WNDCLASSW wc = {};
    wc.lpfnWndProc = CanvasWndProc;
    wc.hInstance = hInstance;
    wc.lpszClassName = CANVAS_CLASS;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.style = CS_DBLCLKS | CS_HREDRAW | CS_VREDRAW;
    RegisterClassW(&wc);
}

HWND CreateImageCanvas(HWND parent, int id, int x, int y, int w, int h) {
    return CreateWindowExW(
        WS_EX_CLIENTEDGE,
        CANVAS_CLASS,
        L"",
        WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS,
        x, y, w, h,
        parent,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
        GetModuleHandleW(nullptr),
        nullptr
    );
}

static std::unique_ptr<Image> LoadImageWithoutLock(const std::wstring& path) {
    HANDLE hFile = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                               nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile == INVALID_HANDLE_VALUE) return nullptr;

    LARGE_INTEGER fileSize = {};
    if (!GetFileSizeEx(hFile, &fileSize) || fileSize.QuadPart <= 0 || fileSize.QuadPart > 256LL * 1024 * 1024) {
        CloseHandle(hFile);
        return nullptr;
    }

    HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, static_cast<SIZE_T>(fileSize.QuadPart));
    if (!hMem) {
        CloseHandle(hFile);
        return nullptr;
    }

    void* pMem = GlobalLock(hMem);
    DWORD bytesRead = 0;
    BOOL ok = pMem && ReadFile(hFile, pMem, static_cast<DWORD>(fileSize.QuadPart), &bytesRead, nullptr);
    GlobalUnlock(hMem);
    CloseHandle(hFile);

    if (!ok || bytesRead != static_cast<DWORD>(fileSize.QuadPart)) {
        GlobalFree(hMem);
        return nullptr;
    }

    IStream* stream = nullptr;
    if (FAILED(CreateStreamOnHGlobal(hMem, TRUE, &stream)) || !stream) {
        GlobalFree(hMem);
        return nullptr;
    }

    std::unique_ptr<Image> img(Image::FromStream(stream));
    stream->Release();
    if (!img || img->GetLastStatus() != Ok) return nullptr;
    return img;
}

void CanvasSetInputImage(HWND hwnd, const std::wstring& path) {
    CanvasState* st = reinterpret_cast<CanvasState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!st) return;
    st->inputImg = LoadImageWithoutLock(path);
    st->zoom = 1.0f;
    st->panOffset = {0, 0};
    InvalidateRect(hwnd, nullptr, FALSE);
}

void CanvasSetOutputImage(HWND hwnd, const std::wstring& path) {
    CanvasState* st = reinterpret_cast<CanvasState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!st) return;
    st->outputImg = LoadImageWithoutLock(path);
    InvalidateRect(hwnd, nullptr, FALSE);
}

void CanvasToggleViewMode(HWND hwnd) {
    CanvasState* st = reinterpret_cast<CanvasState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!st) return;
    st->mode = (st->mode == CanvasViewMode::SideBySide) ? CanvasViewMode::SplitSlider : CanvasViewMode::SideBySide;
    InvalidateRect(hwnd, nullptr, FALSE);
}

CanvasViewMode CanvasGetViewMode(HWND hwnd) {
    CanvasState* st = reinterpret_cast<CanvasState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!st) return CanvasViewMode::SideBySide;
    return st->mode;
}
