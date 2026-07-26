#pragma once

#include <windows.h>

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "platform/ControlPanel.h"
#include "platform/MenuBuilder.h"
#include "platform/StatusBarView.h"

namespace mex {

// Posted by the orbit worker thread to wake the pump. Nothing but the post
// itself happens off the main thread (design §9).
constexpr UINT kMessageOrbitReady = WM_APP + 1;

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

    // Menu, accelerator and control-panel button commands (see Commands.h).
    std::function<void(int commandId)> onCommand;
    std::function<void(int iterations)> onIterationsChanged;
    std::function<void(int paletteIndex)> onPaletteChanged;

    // A reference orbit finished computing and is waiting to be collected.
    std::function<void()> onOrbitReady;
};

// The top-level window: menu bar, control panel, status bar, and the child HWND
// that owns the Vulkan surface. Knows nothing about Vulkan or the fractal maths
// (design §2, platform layer).
class MainWindow {
public:
    MainWindow() = default;
    ~MainWindow();

    MainWindow(const MainWindow&) = delete;
    MainWindow& operator=(const MainWindow&) = delete;

    void create(HINSTANCE instance, const wchar_t* title, int logicalWidth, int logicalHeight,
                const std::vector<std::wstring>& paletteNames, WindowCallbacks callbacks);
    void show(int showCommand);

    HINSTANCE instance() const { return instance_; }
    HWND hwnd() const { return hwnd_; }
    HWND fractalHwnd() const { return fractalHwnd_; }
    HACCEL accelerators() const { return menu_.accelerators(); }

    // Pixel size of the fractal child.
    void fractalSize(uint32_t& width, uint32_t& height) const;

    // Reflect application state into the chrome. None of these fire callbacks.
    void setIterations(int iterations);
    void setPalette(int index);
    void setStatus(StatusBarView::Part part, const std::wstring& text);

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

    MenuBuilder menu_;
    ControlPanel panel_;
    StatusBarView status_;

    WindowCallbacks callbacks_;
    UINT dpi_ = USER_DEFAULT_SCREEN_DPI;
    bool inModalLoop_ = false;
};

}  // namespace mex
