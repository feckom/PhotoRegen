#pragma once
#include <windows.h>
#include <string>

enum class CanvasViewMode {
    SideBySide,
    SplitSlider
};

void RegisterImageCanvasClass(HINSTANCE hInstance);
HWND CreateImageCanvas(HWND parent, int id, int x, int y, int w, int h);
void CanvasSetInputImage(HWND hwnd, const std::wstring& path);
void CanvasSetOutputImage(HWND hwnd, const std::wstring& path);
void CanvasToggleViewMode(HWND hwnd);
CanvasViewMode CanvasGetViewMode(HWND hwnd);
