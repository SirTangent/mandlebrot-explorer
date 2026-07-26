#include "platform/MainWindow.h"

#include <commctrl.h>
#include <windowsx.h>  // GET_X_LPARAM / GET_Y_LPARAM

#include "platform/Commands.h"
#include "platform/UiSupport.h"
#include "util/Log.h"

#include <algorithm>

namespace mex {
namespace {

constexpr const wchar_t* kMainClass = L"MandelbrotExplorerMain";
constexpr const wchar_t* kFractalClass = L"MandelbrotExplorerFractalView";

// Keeps frames flowing while the user drags the window border. Without this the
// modal resize loop starves the main pump and the window appears frozen
// (design review §10 P3).
constexpr UINT_PTR kResizeTimerId = 1;
constexpr UINT kResizeTimerMs = 10;

// Smallest usable fractal area; the chrome is added on top of this.
constexpr int kMinFractalWidth = 320;
constexpr int kMinFractalHeight = 240;

constexpr DWORD kMainStyle = WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN;

}  // namespace

MainWindow::~MainWindow() {
    if (background_) {
        DeleteObject(background_);
        background_ = nullptr;
    }
}

void MainWindow::registerClasses(HINSTANCE instance) {
    background_ = CreateSolidBrush(RGB(32, 32, 36));

    WNDCLASSEXW mainClass{};
    mainClass.cbSize = sizeof(mainClass);
    mainClass.style = CS_HREDRAW | CS_VREDRAW;
    mainClass.lpfnWndProc = &MainWindow::mainProcThunk;
    mainClass.hInstance = instance;
    mainClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    mainClass.hbrBackground = background_;
    mainClass.lpszClassName = kMainClass;
    if (!RegisterClassExW(&mainClass)) {
        throw std::runtime_error("RegisterClassExW failed for the main window class.");
    }

    // No background brush and no erase: the Vulkan swapchain owns every pixel of
    // this child, so letting GDI paint it would flicker.
    WNDCLASSEXW fractalClass{};
    fractalClass.cbSize = sizeof(fractalClass);
    fractalClass.style = CS_HREDRAW | CS_VREDRAW;
    fractalClass.lpfnWndProc = &MainWindow::fractalProcThunk;
    fractalClass.hInstance = instance;
    fractalClass.hCursor = LoadCursorW(nullptr, IDC_CROSS);
    fractalClass.hbrBackground = nullptr;
    fractalClass.lpszClassName = kFractalClass;
    if (!RegisterClassExW(&fractalClass)) {
        throw std::runtime_error("RegisterClassExW failed for the fractal view class.");
    }
}

void MainWindow::create(HINSTANCE instance, const wchar_t* title, int logicalWidth,
                        int logicalHeight, const std::vector<std::wstring>& paletteNames,
                        WindowCallbacks callbacks) {
    instance_ = instance;
    callbacks_ = std::move(callbacks);

    INITCOMMONCONTROLSEX controls{};
    controls.dwSize = sizeof(controls);
    controls.dwICC = ICC_BAR_CLASSES | ICC_STANDARD_CLASSES;
    InitCommonControlsEx(&controls);

    registerClasses(instance);

    // The menu exists before the window so its height is included in the
    // requested client size.
    HMENU menu = menu_.build(paletteNames);

    dpi_ = GetDpiForSystem();
    RECT rect{0, 0, ui::scale(logicalWidth, dpi_), ui::scale(logicalHeight, dpi_)};
    AdjustWindowRectExForDpi(&rect, kMainStyle, TRUE, 0, dpi_);

    hwnd_ = CreateWindowExW(0, kMainClass, title, kMainStyle, CW_USEDEFAULT, CW_USEDEFAULT,
                            rect.right - rect.left, rect.bottom - rect.top, nullptr, menu, instance,
                            this);
    if (!hwnd_) {
        throw std::runtime_error("CreateWindowExW failed for the main window.");
    }
    dpi_ = GetDpiForWindow(hwnd_);

    fractalHwnd_ = CreateWindowExW(0, kFractalClass, L"", WS_CHILD | WS_VISIBLE, 0, 0, 1, 1, hwnd_,
                                   nullptr, instance, this);
    if (!fractalHwnd_) {
        throw std::runtime_error("CreateWindowExW failed for the fractal view.");
    }

    PanelCallbacks panelCallbacks;
    panelCallbacks.onIterations = [this](int iterations) {
        if (callbacks_.onIterationsChanged) {
            callbacks_.onIterationsChanged(iterations);
        }
    };
    panelCallbacks.onPalette = [this](int index) {
        if (callbacks_.onPaletteChanged) {
            callbacks_.onPaletteChanged(index);
        }
    };
    panelCallbacks.onCommand = [this](int id) {
        if (callbacks_.onCommand) {
            callbacks_.onCommand(id);
        }
    };
    panel_.create(instance, hwnd_, dpi_, std::move(panelCallbacks));
    panel_.setPalettes(paletteNames);

    status_.create(instance, hwnd_, dpi_);

    layout();
    log::info("Window created at {}x{} logical ({} DPI)", logicalWidth, logicalHeight, dpi_);
}

void MainWindow::show(int showCommand) {
    ShowWindow(hwnd_, showCommand);
    UpdateWindow(hwnd_);
}

void MainWindow::fractalSize(uint32_t& width, uint32_t& height) const {
    RECT rect{};
    if (fractalHwnd_ && GetClientRect(fractalHwnd_, &rect)) {
        width = static_cast<uint32_t>(std::max<LONG>(rect.right - rect.left, 0));
        height = static_cast<uint32_t>(std::max<LONG>(rect.bottom - rect.top, 0));
    } else {
        width = 0;
        height = 0;
    }
}

void MainWindow::setIterations(int iterations) {
    panel_.setIterations(iterations);
}

void MainWindow::setPalette(int index) {
    panel_.setPalette(index);
    menu_.setPalette(index);
}

void MainWindow::setStatus(StatusBarView::Part part, const std::wstring& text) {
    status_.setText(part, text);
}

void MainWindow::resizeClientArea(int width, int height) {
    RECT rect{0, 0, width, height};
    AdjustWindowRectExForDpi(&rect, kMainStyle, TRUE, 0, GetDpiForWindow(hwnd_));
    SetWindowPos(hwnd_, nullptr, 0, 0, rect.right - rect.left, rect.bottom - rect.top,
                 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
}

void MainWindow::layout() {
    if (!hwnd_ || !fractalHwnd_) {
        return;
    }
    RECT client{};
    GetClientRect(hwnd_, &client);
    const int clientWidth = static_cast<int>(client.right - client.left);
    const int clientHeight = static_cast<int>(client.bottom - client.top);

    status_.relayout(clientWidth);
    const int statusHeight = status_.height();

    const int panelWidth = std::min(ui::scale(ControlPanel::kLogicalWidth, dpi_), clientWidth);
    const int contentHeight = std::max(clientHeight - statusHeight, 0);
    const int fractalWidth = std::max(clientWidth - panelWidth, 0);

    const RECT panelArea{clientWidth - panelWidth, 0, clientWidth, contentHeight};
    panel_.setBounds(panelArea);

    SetWindowPos(fractalHwnd_, nullptr, 0, 0, fractalWidth, contentHeight,
                 SWP_NOZORDER | SWP_NOACTIVATE);
}

void MainWindow::notifyResize() {
    if (!callbacks_.onFractalResize) {
        return;
    }
    uint32_t width = 0;
    uint32_t height = 0;
    fractalSize(width, height);
    callbacks_.onFractalResize(width, height);
}

LRESULT CALLBACK MainWindow::mainProcThunk(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    MainWindow* self = nullptr;
    if (message == WM_NCCREATE) {
        auto* create = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = static_cast<MainWindow*>(create->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    } else {
        self = reinterpret_cast<MainWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self) {
        return self->mainProc(hwnd, message, wParam, lParam);
    }
    return DefWindowProcW(hwnd, message, wParam, lParam);
}

LRESULT MainWindow::mainProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
        case WM_SIZE:
            layout();
            notifyResize();
            if (callbacks_.onRedrawRequest) {
                callbacks_.onRedrawRequest();
            }
            return 0;

        case WM_ENTERSIZEMOVE:
            inModalLoop_ = true;
            SetTimer(hwnd, kResizeTimerId, kResizeTimerMs, nullptr);
            return 0;

        case WM_EXITSIZEMOVE:
            inModalLoop_ = false;
            KillTimer(hwnd, kResizeTimerId);
            return 0;

        case WM_TIMER:
            if (wParam == kResizeTimerId && callbacks_.onRedrawRequest) {
                callbacks_.onRedrawRequest();
            }
            return 0;

        case kMessageOrbitReady:
            if (callbacks_.onOrbitReady) {
                callbacks_.onOrbitReady();
            }
            return 0;

        case WM_COMMAND:
            // Menu items and accelerators arrive with a null control handle;
            // the panel's own controls are handled by the panel window.
            if (lParam == 0 && callbacks_.onCommand) {
                callbacks_.onCommand(LOWORD(wParam));
                return 0;
            }
            break;

        case WM_NOTIFY: {
            const auto* header = reinterpret_cast<const NMHDR*>(lParam);
            if (header && header->hwndFrom == status_.hwnd() && header->code == NM_DBLCLK) {
                // Double-clicking the coordinates copies them: the status bar
                // can only show a truncated centre (design review §10 P2).
                if (callbacks_.onCommand) {
                    callbacks_.onCommand(kCmdCopyLocation);
                }
                return 0;
            }
            break;
        }

        case WM_PAINT: {
            PAINTSTRUCT paint{};
            BeginPaint(hwnd, &paint);
            EndPaint(hwnd, &paint);
            if (callbacks_.onRedrawRequest) {
                callbacks_.onRedrawRequest();
            }
            return 0;
        }

        case WM_GETMINMAXINFO: {
            const UINT dpi = hwnd_ ? GetDpiForWindow(hwnd) : GetDpiForSystem();
            const int minWidth =
                ui::scale(kMinFractalWidth + ControlPanel::kLogicalWidth, dpi);
            const int minHeight = ui::scale(kMinFractalHeight, dpi) + status_.height();
            RECT rect{0, 0, minWidth, minHeight};
            AdjustWindowRectExForDpi(&rect, kMainStyle, TRUE, 0, dpi);
            auto* info = reinterpret_cast<MINMAXINFO*>(lParam);
            info->ptMinTrackSize.x = rect.right - rect.left;
            info->ptMinTrackSize.y = rect.bottom - rect.top;
            return 0;
        }

        case WM_DPICHANGED: {
            // PerMonitorV2: adopt the suggested rect so the window keeps its
            // physical size when it moves to a differently scaled monitor, then
            // rebuild the chrome's fonts and metrics at the new scale.
            dpi_ = HIWORD(wParam);
            panel_.updateDpi(dpi_);
            status_.updateDpi(dpi_);
            const auto* suggested = reinterpret_cast<const RECT*>(lParam);
            SetWindowPos(hwnd, nullptr, suggested->left, suggested->top,
                         suggested->right - suggested->left, suggested->bottom - suggested->top,
                         SWP_NOZORDER | SWP_NOACTIVATE);
            layout();
            return 0;
        }

        case WM_MOUSEWHEEL:
            forwardWheel(wParam, lParam);
            return 0;

        case WM_KEYDOWN:
            if (callbacks_.onKeyDown) {
                callbacks_.onKeyDown(static_cast<int>(wParam));
            }
            return 0;

        case WM_ERASEBKGND:
            return 1;

        case WM_DESTROY:
            KillTimer(hwnd, kResizeTimerId);
            PostQuitMessage(0);
            return 0;

        default:
            break;
    }
    return DefWindowProcW(hwnd, message, wParam, lParam);
}

void MainWindow::forwardWheel(WPARAM wParam, LPARAM lParam) {
    if (!callbacks_.onWheel || !fractalHwnd_) {
        return;
    }
    POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
    ScreenToClient(fractalHwnd_, &point);

    RECT client{};
    GetClientRect(fractalHwnd_, &client);
    if (point.x < client.left || point.x >= client.right || point.y < client.top ||
        point.y >= client.bottom) {
        return;  // Cursor is over the chrome, not the fractal.
    }
    callbacks_.onWheel(point.x, point.y, GET_WHEEL_DELTA_WPARAM(wParam));
}

LRESULT CALLBACK MainWindow::fractalProcThunk(HWND hwnd, UINT message, WPARAM wParam,
                                              LPARAM lParam) {
    MainWindow* self = nullptr;
    if (message == WM_NCCREATE) {
        auto* create = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = static_cast<MainWindow*>(create->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    } else {
        self = reinterpret_cast<MainWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self) {
        return self->fractalProc(hwnd, message, wParam, lParam);
    }
    return DefWindowProcW(hwnd, message, wParam, lParam);
}

LRESULT MainWindow::fractalProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
        case WM_ERASEBKGND:
            // Vulkan presents into this window; GDI must not touch it.
            return 1;

        case WM_PAINT: {
            PAINTSTRUCT paint{};
            BeginPaint(hwnd, &paint);
            EndPaint(hwnd, &paint);
            return 0;
        }

        case WM_LBUTTONDOWN:
            // Focus here so the wheel and keyboard reach this window directly.
            SetFocus(hwnd);
            SetCapture(hwnd);
            if (callbacks_.onMouseDown) {
                callbacks_.onMouseDown(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
            }
            return 0;

        case WM_MOUSEMOVE:
            if (callbacks_.onMouseMove) {
                callbacks_.onMouseMove(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
            }
            return 0;

        case WM_LBUTTONUP:
            ReleaseCapture();
            if (callbacks_.onMouseUp) {
                callbacks_.onMouseUp();
            }
            return 0;

        case WM_CAPTURECHANGED:
            if (callbacks_.onMouseUp) {
                callbacks_.onMouseUp();
            }
            return 0;

        case WM_MOUSEWHEEL:
            forwardWheel(wParam, lParam);
            return 0;

        case WM_KEYDOWN:
            if (callbacks_.onKeyDown) {
                callbacks_.onKeyDown(static_cast<int>(wParam));
            }
            return 0;

        default:
            break;
    }
    return DefWindowProcW(hwnd, message, wParam, lParam);
}

}  // namespace mex
