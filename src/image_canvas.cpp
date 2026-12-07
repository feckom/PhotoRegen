#include "image_canvas.h"
#include <gdiplus.h>
#include <wincodec.h>
#include <memory>
#include <algorithm>

using namespace Gdiplus;

// Each image (0 = source/input, 1 = target/output) keeps its own zoom and pan.
struct PanelView {
    float zoom = 1.0f;
    POINT pan = {0, 0};
};

enum PanelIndex { PANEL_INPUT = 0, PANEL_OUTPUT = 1 };

struct CanvasState {
    std::unique_ptr<Image> inputImg;
    std::unique_ptr<Image> outputImg;
    CanvasViewMode mode = CanvasViewMode::SideBySide;
    float splitRatio = 0.5f;
    bool draggingSplit = false;
    PanelView views[2];
    int activePanel = PANEL_INPUT;   // panel that is being dragged (pan)
    bool panning = false;
    POINT lastMouse = {0, 0};
};

static const wchar_t* CANVAS_CLASS = L"PhotoRegenImageCanvas";

static void DrawFitImage(Graphics& g, Image* img, const RectF& targetRect, const PanelView& view) {
    if (!img) return;
    UINT iw = img->GetWidth();
    UINT ih = img->GetHeight();
    if (iw == 0 || ih == 0) return;

    float scaleX = targetRect.Width / static_cast<float>(iw);
    float scaleY = targetRect.Height / static_cast<float>(ih);
    float scale = std::min(scaleX, scaleY) * view.zoom;

    float dw = iw * scale;
    float dh = ih * scale;
    float dx = targetRect.X + (targetRect.Width - dw) * 0.5f + static_cast<float>(view.pan.x);
    float dy = targetRect.Y + (targetRect.Height - dh) * 0.5f + static_cast<float>(view.pan.y);

    // Bilinear is fast and stable for large photos; bicubic on big downscales can produce broken tiles.
    g.SetInterpolationMode(InterpolationModeHighQualityBilinear);
    g.DrawImage(img, dx, dy, dw, dh);
}

// Returns the panel under client-x position: left/first half is the input, the rest is the output.
static int PanelAtX(const CanvasState* st, int x, int clientWidth) {
    if (st->mode == CanvasViewMode::SplitSlider) {
        float splitX = clientWidth * st->splitRatio;
        return (x < splitX) ? PANEL_INPUT : PANEL_OUTPUT;
    }
    return (x < clientWidth * 0.5f) ? PANEL_INPUT : PANEL_OUTPUT;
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
        if (!st || w <= 0 || h <= 0) {
            EndPaint(hwnd, &ps);
            return 0;
        }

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
            DrawFitImage(g, st->inputImg.get(), leftRect, st->views[PANEL_INPUT]);
            g.ResetClip();

            g.SetClip(rightRect);
            DrawFitImage(g, st->outputImg.get(), rightRect, st->views[PANEL_OUTPUT]);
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
            DrawFitImage(g, st->inputImg.get(), fullRect, st->views[PANEL_INPUT]);
            g.ResetClip();

            RectF rightClip(splitX, 0.0f, static_cast<float>(w) - splitX, static_cast<float>(h));
            g.SetClip(rightClip);
            DrawFitImage(g, st->outputImg ? st->outputImg.get() : st->inputImg.get(), fullRect,
                         st->outputImg ? st->views[PANEL_OUTPUT] : st->views[PANEL_INPUT]);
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
        if (!st) return 0;
        SetFocus(hwnd);
        int x = static_cast<short>(LOWORD(lParam));
        int y = static_cast<short>(HIWORD(lParam));
        RECT rc;
        GetClientRect(hwnd, &rc);
        int cw = rc.right - rc.left;
        if (st->mode == CanvasViewMode::SplitSlider) {
            float splitX = cw * st->splitRatio;
            if (std::abs(x - splitX) < 12.0f) {
                st->draggingSplit = true;
                SetCapture(hwnd);
                return 0;
            }
        }
        // Clicking an image selects it: dragging pans only that image.
        st->activePanel = PanelAtX(st, x, cw);
        st->panning = true;
        st->lastMouse = {x, y};
        SetCapture(hwnd);
        return 0;
    }
    case WM_MOUSEMOVE: {
        if (!st) return 0;
        int x = static_cast<short>(LOWORD(lParam));
        int y = static_cast<short>(HIWORD(lParam));
        if (st->draggingSplit) {
            RECT rc;
            GetClientRect(hwnd, &rc);
            int w = std::max(1, static_cast<int>(rc.right - rc.left));
            st->splitRatio = std::clamp(static_cast<float>(x) / static_cast<float>(w), 0.05f, 0.95f);
            InvalidateRect(hwnd, nullptr, FALSE);
        } else if (st->panning) {
            PanelView& view = st->views[st->activePanel];
            view.pan.x += (x - st->lastMouse.x);
            view.pan.y += (y - st->lastMouse.y);
            st->lastMouse = {x, y};
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    }
    case WM_LBUTTONUP: {
        if (!st) return 0;
        st->draggingSplit = false;
        st->panning = false;
        ReleaseCapture();
        return 0;
    }
    case WM_MOUSEWHEEL: {
        if (!st) return 0;
        short delta = GET_WHEEL_DELTA_WPARAM(wParam);
        float factor = (delta > 0) ? 1.1f : 0.9f;
        // Wheel lParam is in screen coordinates; zoom the image under the cursor.
        POINT pt = {static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam))};
        ScreenToClient(hwnd, &pt);
        RECT rc;
        GetClientRect(hwnd, &rc);
        int panel = PanelAtX(st, pt.x, rc.right - rc.left);
        PanelView& view = st->views[panel];
        view.zoom = std::clamp(view.zoom * factor, 0.25f, 8.0f);
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }
    case WM_RBUTTONDBLCLK: {
        if (!st) return 0;
        int x = static_cast<short>(LOWORD(lParam));
        RECT rc;
        GetClientRect(hwnd, &rc);
        // Reset only the image that was double-clicked.
        PanelView& view = st->views[PanelAtX(st, x, rc.right - rc.left)];
        view.zoom = 1.0f;
        view.pan = {0, 0};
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

// Decodes through WIC (PNG, JPEG, BMP, WEBP, ...) into an in-memory bitmap, so the file is not kept open.
static std::unique_ptr<Image> LoadImageWithoutLock(const std::wstring& path) {
    const HRESULT co = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    IWICImagingFactory* factory = nullptr;
    IWICBitmapDecoder* decoder = nullptr;
    IWICBitmapFrameDecode* frame = nullptr;
    IWICFormatConverter* converter = nullptr;
    std::unique_ptr<Bitmap> bmp;
    UINT w = 0, h = 0;

    if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                   IID_PPV_ARGS(&factory))) &&
        SUCCEEDED(factory->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ,
                                                     WICDecodeMetadataCacheOnDemand, &decoder)) &&
        SUCCEEDED(decoder->GetFrame(0, &frame)) &&
        SUCCEEDED(factory->CreateFormatConverter(&converter)) &&
        SUCCEEDED(converter->Initialize(frame, GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone,
                                        nullptr, 0.0, WICBitmapPaletteTypeCustom)) &&
        SUCCEEDED(converter->GetSize(&w, &h)) && w > 0 && h > 0) {
        bmp = std::make_unique<Bitmap>(static_cast<INT>(w), static_cast<INT>(h), PixelFormat32bppPARGB);
        BitmapData data = {};
        Rect rect(0, 0, static_cast<INT>(w), static_cast<INT>(h));
        if (bmp->LockBits(&rect, ImageLockModeWrite, PixelFormat32bppPARGB, &data) == Ok) {
            const HRESULT hr = (data.Stride > 0)
                ? converter->CopyPixels(nullptr, static_cast<UINT>(data.Stride),
                                        static_cast<UINT>(data.Stride) * h,
                                        static_cast<BYTE*>(data.Scan0))
                : E_FAIL;
            bmp->UnlockBits(&data);
            if (FAILED(hr)) bmp.reset();
        } else {
            bmp.reset();
        }
    }

    if (converter) converter->Release();
    if (frame) frame->Release();
    if (decoder) decoder->Release();
    if (factory) factory->Release();
    if (SUCCEEDED(co)) CoUninitialize();
    return bmp;
}

bool CanvasSetInputImage(HWND hwnd, const std::wstring& path) {
    CanvasState* st = reinterpret_cast<CanvasState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!st) return false;
    st->inputImg = LoadImageWithoutLock(path);
    st->views[PANEL_INPUT] = PanelView{};
    InvalidateRect(hwnd, nullptr, FALSE);
    return st->inputImg != nullptr;
}

bool CanvasSetOutputImage(HWND hwnd, const std::wstring& path) {
    CanvasState* st = reinterpret_cast<CanvasState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!st) return false;
    st->outputImg = LoadImageWithoutLock(path);
    st->views[PANEL_OUTPUT] = PanelView{};
    InvalidateRect(hwnd, nullptr, FALSE);
    return st->outputImg != nullptr;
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
