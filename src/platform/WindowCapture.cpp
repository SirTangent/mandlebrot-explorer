#include "platform/WindowCapture.h"

namespace mex {
namespace {

// PrintWindow flag that asks for the composited content of the window rather
// than a WM_PRINT repaint. Not declared by every SDK header revision.
constexpr UINT kRenderFullContent = 0x00000002;

}  // namespace

bool captureWindow(HWND hwnd, std::vector<uint8_t>& bgra, uint32_t& width, uint32_t& height) {
    RECT rect{};
    if (!hwnd || !GetWindowRect(hwnd, &rect)) {
        return false;
    }
    const int w = rect.right - rect.left;
    const int h = rect.bottom - rect.top;
    if (w <= 0 || h <= 0) {
        return false;
    }

    HDC screen = GetDC(nullptr);
    if (!screen) {
        return false;
    }
    HDC memory = CreateCompatibleDC(screen);
    if (!memory) {
        ReleaseDC(nullptr, screen);
        return false;
    }

    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = w;
    info.bmiHeader.biHeight = -h;  // Negative: top-down, matching the BMP writer.
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;

    void* pixels = nullptr;
    HBITMAP bitmap = CreateDIBSection(memory, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
    bool ok = false;
    if (bitmap && pixels) {
        HGDIOBJ previous = SelectObject(memory, bitmap);
        if (PrintWindow(hwnd, memory, kRenderFullContent)) {
            GdiFlush();
            const size_t bytes = static_cast<size_t>(w) * static_cast<size_t>(h) * 4;
            bgra.assign(static_cast<const uint8_t*>(pixels),
                        static_cast<const uint8_t*>(pixels) + bytes);
            width = static_cast<uint32_t>(w);
            height = static_cast<uint32_t>(h);
            ok = true;
        }
        SelectObject(memory, previous);
    }

    if (bitmap) {
        DeleteObject(bitmap);
    }
    DeleteDC(memory);
    ReleaseDC(nullptr, screen);
    return ok;
}

}  // namespace mex
