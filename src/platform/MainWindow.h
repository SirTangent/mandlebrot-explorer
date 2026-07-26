#pragma once

#include <windows.h>

#include <cstdint>
#include <functional>

namespace mex {

struct WindowCallbacks {
    // Fired whenever the fractal child's pixel size changes.
    std::function<void(uint32_t width, uint32_t height)> onFractalResize;
    // Fired when the window needs a frame: WM_PAINT, or the timer that keeps
    // rendering alive inside the modal resize loop.
    std::function<void()> onRedrawRequest;

    // Mouse coordinates are client-space pixels of the fractal child.
    std::function<void(int x, int y)> onMouseDown;
    std::function<void(int x, int y)> onMouseMove;
    std::function<void()> onMouseUp;
    std::function<void(int x, int y, int wheelDelta)> onWheel;
    std::function<void(int virtualKey)> onKeyDown;
};

// The top-level window plus the child HWND that owns the Vulkan surface.
// Knows nothing about Vulkan or the fractal maths (design §2, platform layer).
class MainWindow {
public:
    MainWindow() = default;
    ~MainWindow();

    MainWindow(const MainWindow&) = delete;
    MainWindow& operator=(const MainWindow&) = delete;

    void create(HINSTANCE instance, const wchar_t* title, int logicalWidth, int logicalHeight,
                WindowCallbacks callbacks);
    void show(int showCommand);

    HWND hwnd() const { return hwnd_; }
    HWND fractalHwnd() const { return fractalHwnd_; }

    // Pixel size of the fractal child.
    void fractalSize(uint32_t& width, uint32_t& height) const;

    // Used by --selftest to exercise swapchain recreation without a human.
    void resizeClientArea(int width, int height);

private:
    static LRESULT CALLBACK mainProcThunk(HWND, UINT, WPARAM, LPARAM);
    static LRESULT CALLBACK fractalProcThunk(HWND, UINT, WPARAM, LPARAM);
    LRESULT mainProc(HWND, UINT, WPARAM, LPARAM);
    LRESULT fractalProc(HWND, UINT, WPARAM, LPARAM);

    void registerClasses(HINSTANCE instance);
    void layout();
    void notifyResize();

    // WM_MOUSEWHEEL carries screen coordinates and is delivered to the focused
    // window rather than the one under the cursor (design review §10 P3), so it
    // is translated and hit-tested against the fractal child here.
    void forwardWheel(WPARAM wParam, LPARAM lParam);

    HINSTANCE instance_ = nullptr;
    HWND hwnd_ = nullptr;
    HWND fractalHwnd_ = nullptr;
    HBRUSH background_ = nullptr;
    WindowCallbacks callbacks_;
    bool inModalLoop_ = false;
};

}  // namespace mex
