#include "app/Application.h"

#include "platform/Commands.h"
#include "platform/FileDialogs.h"
#include "platform/GotoDialog.h"
#include "platform/UiSupport.h"
#include "platform/WindowCapture.h"
#include "render/PaletteLut.h"
#include "util/BmpWriter.h"
#include "util/Log.h"

#include <cmath>
#include <format>
#include <iterator>
#include <string>
#include <vector>

namespace mex {
namespace {

constexpr int kDefaultWidth = 1280;
constexpr int kDefaultHeight = 800;

// Fraction digits the status bar shows before eliding. The full value goes to
// the clipboard instead (design review §10 P2).
constexpr size_t kStatusFractionDigits = 14;

// A boundary point deep enough to be worth zooming into during the self test.
constexpr const char* kSeahorseReal = "-0.743643887037158704752191506114774";
constexpr const char* kSeahorseImag = "0.131825904205311970493132056385139";

std::wstring elide(const std::string& text, size_t fractionDigits) {
    const size_t dot = text.find('.');
    if (dot == std::string::npos || text.size() <= dot + 1 + fractionDigits) {
        return ui::widen(text);
    }
    return ui::widen(text.substr(0, dot + 1 + fractionDigits)) + L"…";
}

std::wstring fileNameOf(const std::wstring& path) {
    const size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? path : path.substr(slash + 1);
}

// Ctrl+C is the Copy Location accelerator, but it also has to keep meaning
// "copy the selection" while a text field has focus.
bool clipboardKeyInTextField(const MSG& message) {
    if (message.message != WM_KEYDOWN || message.wParam != 'C' ||
        (GetKeyState(VK_CONTROL) & 0x8000) == 0) {
        return false;
    }
    HWND focus = GetFocus();
    wchar_t className[16]{};
    return focus && GetClassNameW(focus, className, static_cast<int>(std::size(className))) &&
           _wcsicmp(className, L"Edit") == 0;
}

std::vector<std::wstring> paletteNames() {
    std::vector<std::wstring> names;
    names.reserve(static_cast<size_t>(PaletteLut::count()));
    for (int i = 0; i < PaletteLut::count(); ++i) {
        names.push_back(ui::widen(PaletteLut::name(i)));
    }
    return names;
}

}  // namespace

int Application::run(HINSTANCE instance, int showCommand, const AppOptions& options) {
    try {
        WindowCallbacks callbacks;
        callbacks.onFractalResize = [this](uint32_t width, uint32_t height) {
            viewport_.setPixelSize(width, height);
            renderer_.resize(width, height);
            viewDirty_ = true;
            needsRedraw_ = true;
            statusDirty_ = true;
        };
        callbacks.onRedrawRequest = [this]() { needsRedraw_ = true; };
        callbacks.onMouseDown = [this](int x, int y) { input_.onMouseDown(x, y); };
        callbacks.onMouseMove = [this](int x, int y) { input_.onMouseMove(x, y); };
        callbacks.onMouseUp = [this]() { input_.onMouseUp(); };
        callbacks.onWheel = [this](int x, int y, int delta) { input_.onWheel(x, y, delta); };
        callbacks.onKeyDown = [this](int key) { onKeyDown(key); };
        callbacks.onCommand = [this](int id) { onCommand(id); };
        callbacks.onIterationsChanged = [this](int iterations) { setIterations(iterations); };
        callbacks.onPaletteChanged = [this](int index) { setPalette(index); };

        window_.create(instance, L"Mandelbrot Explorer", kDefaultWidth, kDefaultHeight,
                       paletteNames(), std::move(callbacks));

        uint32_t width = 0;
        uint32_t height = 0;
        window_.fractalSize(width, height);

        viewport_.setPixelSize(width, height);
        input_.attach(&viewport_, [this]() { onViewportChanged(); });

        if (options.hasStartLocation) {
            viewport_.setMagnification(options.startMagnification);
            viewport_.setCenter(options.startReal, options.startImag);
            if (options.startIterations > 0) {
                viewport_.setMaxIterations(options.startIterations);
            }
            log::info("Start location: {} + {}i at {:.3e}x, {} iterations",
                      viewport_.centerXString(25), viewport_.centerYString(25),
                      viewport_.magnification(), viewport_.maxIterations());
        }

        renderer_.init(window_.fractalHwnd(), width, height);
        pushViewToRenderer();
        syncControls();
        updateStatus();

        const GpuInfo& gpu = renderer_.gpu();
        log::info("Renderer on {} (fp64 {})", gpu.name, gpu.shaderFloat64 ? "available" : "absent");
        log::info("Controls: drag to pan, wheel to zoom, R reset, P palette, +/- iterations");

        window_.show(showCommand);

        pumpAndRender(options);

        renderer_.destroy();
    } catch (const std::exception& error) {
        log::error("fatal: {}", error.what());
        const std::wstring wide = ui::widen(error.what());
        MessageBoxW(nullptr, wide.c_str(), L"Mandelbrot Explorer", MB_ICONERROR | MB_OK);
        return 2;
    }

    const int validationErrors = log::validationErrorCount();
    if (validationErrors > 0) {
        log::error("{} validation error(s) reported", validationErrors);
        return 1;
    }
    if (selfTestFailed_) {
        log::error("self test reported a failed check");
        return 1;
    }
    log::info("Clean exit after {} presented frame(s), {} compute dispatch(es)",
              renderer_.framesPresented(), renderer_.computeDispatches());
    return 0;
}

void Application::onViewportChanged() {
    viewDirty_ = true;
    needsRedraw_ = true;
    statusDirty_ = true;
}

void Application::pushViewToRenderer() {
    uint32_t width = 0;
    uint32_t height = 0;
    window_.fractalSize(width, height);
    if (width == 0 || height == 0) {
        return;
    }

    const double unit = viewport_.unitsPerPixel();

    // Milestone 2 iterates directly in double, so the arbitrary-precision centre
    // is collapsed here. Milestone 5 keeps the centre exact and sends deltas
    // relative to the reference orbit instead.
    ViewParams params;
    params.originX =
        viewport_.centerX().toDouble() - (static_cast<double>(width) * 0.5 - 0.5) * unit;
    params.originY =
        viewport_.centerY().toDouble() + (static_cast<double>(height) * 0.5 - 0.5) * unit;
    params.stepX = unit;
    params.stepY = -unit;  // Screen y grows downward, the imaginary axis upward.
    params.maxIterations = viewport_.maxIterations();

    renderer_.setView(params);
    viewDirty_ = false;
}

void Application::syncControls() {
    window_.setIterations(viewport_.maxIterations());
    window_.setPalette(renderer_.palette());
}

void Application::updateStatus() {
    const int digits = viewport_.requiredDecimalDigits();
    window_.setStatus(StatusBarView::kPartReal,
                      L"Re " + elide(viewport_.centerXString(digits), kStatusFractionDigits));
    window_.setStatus(StatusBarView::kPartImag,
                      L"Im " + elide(viewport_.centerYString(digits), kStatusFractionDigits));
    window_.setStatus(StatusBarView::kPartZoom,
                      ui::widen(std::format("Zoom {:.3e}", viewport_.magnification())));
    window_.setStatus(StatusBarView::kPartIterations,
                      ui::widen(std::format("Iter {}", viewport_.maxIterations())));
    window_.setStatus(StatusBarView::kPartMessage, message_);
    statusDirty_ = false;
}

std::wstring Application::locationText() const {
    const int digits = viewport_.requiredDecimalDigits();
    return ui::widen(std::format("re = {}\r\nim = {}\r\nmag = {:.6e}\r\niter = {}\r\n",
                                 viewport_.centerXString(digits), viewport_.centerYString(digits),
                                 viewport_.magnification(), viewport_.maxIterations()));
}

void Application::setIterations(int iterations) {
    viewport_.setMaxIterations(iterations);
    window_.setIterations(viewport_.maxIterations());
    log::info("Max iterations: {}", viewport_.maxIterations());
    onViewportChanged();
}

void Application::setPalette(int index) {
    renderer_.setPalette(index);
    window_.setPalette(renderer_.palette());
    log::info("Palette: {}", PaletteLut::name(renderer_.palette()));
    needsRedraw_ = true;
}

void Application::resetView() {
    viewport_.reset();
    syncControls();
    onViewportChanged();
}

void Application::promptForLocation() {
    const int digits = viewport_.requiredDecimalDigits();
    LocationValues values;
    values.real = ui::widen(viewport_.centerXString(digits));
    values.imag = ui::widen(viewport_.centerYString(digits));
    values.magnification = ui::widen(std::format("{:.6e}", viewport_.magnification()));
    values.iterations = viewport_.maxIterations();

    needsRedraw_ = true;  // The dialog covered the view while it was up.
    if (!showGotoDialog(window_.instance(), window_.hwnd(), values)) {
        return;
    }

    // Magnification first: it decides how many limbs the centre needs, and the
    // centre is parsed to that precision.
    const double magnification = std::wcstod(values.magnification.c_str(), nullptr);
    if (magnification > 0.0) {
        viewport_.setMagnification(magnification);
    }
    viewport_.setCenter(ui::narrow(values.real), ui::narrow(values.imag));
    if (values.iterations > 0) {
        viewport_.setMaxIterations(values.iterations);
    }
    log::info("Go to: {} + {}i at {:.3e}x", viewport_.centerXString(25),
              viewport_.centerYString(25), viewport_.magnification());
    syncControls();
    onViewportChanged();
}

void Application::copyLocation() {
    if (ui::copyToClipboard(window_.hwnd(), locationText())) {
        message_ = L"Location copied";
    } else {
        message_ = L"Clipboard unavailable";
    }
    statusDirty_ = true;
}

void Application::showAbout() {
    const GpuInfo& gpu = renderer_.gpu();
    const std::wstring text =
        L"Mandelbrot Explorer\r\n"
        L"Win32 + Vulkan deep-zoom renderer\r\n\r\n"
        L"GPU: " +
        ui::widen(gpu.name) + L"\r\nfp64: " + (gpu.shaderFloat64 ? L"available" : L"absent") +
        L"\r\n\r\nDrag to pan, wheel to zoom at the cursor.\r\n"
        L"R reset, P palette, +/- iterations.";
    MessageBoxW(window_.hwnd(), text.c_str(), L"About Mandelbrot Explorer",
                MB_ICONINFORMATION | MB_OK);
    needsRedraw_ = true;
}

void Application::saveImage() {
    std::wstring path = lastSavePath_;
    needsRedraw_ = true;
    if (!saveImageDialog(window_.hwnd(), path)) {
        return;
    }
    lastSavePath_ = path;
    pendingSavePath_ = path;
    quitAfterSave_ = false;
    renderer_.requestCapture();
}

void Application::servicePendingSave() {
    if (pendingSavePath_.empty()) {
        return;
    }
    std::vector<uint8_t> pixels;
    uint32_t width = 0;
    uint32_t height = 0;
    if (!renderer_.takeCapture(pixels, width, height)) {
        return;  // Still waiting on the frame that carries the copy.
    }

    if (writeBmp(pendingSavePath_, pixels, width, height)) {
        log::info("Saved {}x{} to {}", width, height, ui::narrow(pendingSavePath_));
        message_ = L"Saved " + fileNameOf(pendingSavePath_);
    } else {
        log::error("Writing {} failed", ui::narrow(pendingSavePath_));
        message_ = L"Save failed";
        selfTestFailed_ = true;
    }
    statusDirty_ = true;
    pendingSavePath_.clear();

    if (quitAfterSave_) {
        PostMessageW(window_.hwnd(), WM_CLOSE, 0, 0);
    }
}

bool Application::captureTo(HWND target, const std::string& path) {
    std::vector<uint8_t> pixels;
    uint32_t width = 0;
    uint32_t height = 0;
    if (captureWindow(target, pixels, width, height) && writeBmp(path, pixels, width, height)) {
        log::info("Captured window {}x{} to {}", width, height, path);
        return true;
    }
    log::error("Capturing the window to {} failed", path);
    selfTestFailed_ = true;
    return false;
}

void Application::captureChrome(const std::string& path) {
    captureTo(window_.hwnd(), path);
    PostMessageW(window_.hwnd(), WM_CLOSE, 0, 0);
}

void Application::captureDialog(const std::string& path) {
    const int digits = viewport_.requiredDecimalDigits();
    LocationValues values;
    values.real = ui::widen(viewport_.centerXString(digits));
    values.imag = ui::widen(viewport_.centerYString(digits));
    values.magnification = ui::widen(std::format("{:.6e}", viewport_.magnification()));
    values.iterations = viewport_.maxIterations();

    showGotoDialog(window_.instance(), window_.hwnd(), values, [&](HWND dialog) {
        captureTo(dialog, path);
        PostMessageW(dialog, WM_CLOSE, 0, 0);
    });
    PostMessageW(window_.hwnd(), WM_CLOSE, 0, 0);
}

void Application::onCommand(int commandId) {
    if (commandId >= kCmdPaletteFirst && commandId < kCmdPaletteFirst + PaletteLut::count()) {
        setPalette(commandId - kCmdPaletteFirst);
        return;
    }

    switch (commandId) {
        case kCmdSaveImage:
            saveImage();
            break;
        case kCmdExit:
            PostMessageW(window_.hwnd(), WM_CLOSE, 0, 0);
            break;
        case kCmdResetView:
            resetView();
            break;
        case kCmdGotoLocation:
            promptForLocation();
            break;
        case kCmdCopyLocation:
            copyLocation();
            break;
        case kCmdIncreaseIterations:
            setIterations(viewport_.maxIterations() * 2);
            break;
        case kCmdDecreaseIterations:
            setIterations(viewport_.maxIterations() / 2);
            break;
        case kCmdAbout:
            showAbout();
            break;
        default:
            break;
    }
}

void Application::onKeyDown(int virtualKey) {
    switch (virtualKey) {
        case 'R':
            resetView();
            break;
        case 'P':
            setPalette((renderer_.palette() + 1) % PaletteLut::count());
            break;
        case VK_OEM_PLUS:
        case VK_ADD:
            setIterations(viewport_.maxIterations() * 2);
            break;
        case VK_OEM_MINUS:
        case VK_SUBTRACT:
            setIterations(viewport_.maxIterations() / 2);
            break;
        case VK_ESCAPE:
            PostMessageW(window_.hwnd(), WM_CLOSE, 0, 0);
            break;
        default:
            break;
    }
}

void Application::pumpAndRender(const AppOptions& options) {
    MSG message{};
    uint32_t selfTestFrame = 0;

    while (!quitRequested_) {
        // Drain the queue first so input and resize always take priority.
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            if (message.message == WM_QUIT) {
                quitRequested_ = true;
                break;
            }
            if (!clipboardKeyInTextField(message) &&
                TranslateAcceleratorW(window_.hwnd(), window_.accelerators(), &message)) {
                continue;
            }
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        if (quitRequested_) {
            break;
        }

        if (viewDirty_) {
            pushViewToRenderer();
        }
        if (statusDirty_) {
            updateStatus();
        }

        // The self test drives frames continuously; interactive runs render only
        // when something invalidated the view or a readback is outstanding.
        // Milestone 4 adds "tiles pending" as a third reason to stay here.
        const bool saving = !pendingSavePath_.empty() || !options.capturePath.empty() ||
                            !options.captureWindowPath.empty() ||
                            !options.captureDialogPath.empty();
        if (options.selfTest || needsRedraw_ || saving) {
            if (renderer_.renderFrame()) {
                needsRedraw_ = false;
            }

            // A few frames of settling first, so the capture is of a painted
            // window rather than of one still being composited.
            if (!options.captureWindowPath.empty()) {
                if (++chromeFrame_ == 8) {
                    captureChrome(options.captureWindowPath);
                }
            } else if (!options.captureDialogPath.empty()) {
                if (++chromeFrame_ == 8) {
                    captureDialog(options.captureDialogPath);
                }
            }

            if (!options.capturePath.empty() && !cliCaptureStarted_) {
                // Give the swapchain and the first compute dispatch a few frames
                // to settle, then ask for the readback.
                if (++captureFrame_ == 5) {
                    pendingSavePath_ = ui::widen(options.capturePath);
                    quitAfterSave_ = true;
                    cliCaptureStarted_ = true;
                    renderer_.requestCapture();
                }
            }
            servicePendingSave();

            if (options.selfTest) {
                ++selfTestFrame;
                runSelfTestStep(selfTestFrame);
                if (selfTestFrame >= options.selfTestFrames) {
                    log::info("Self test finished after {} frames", selfTestFrame);
                    PostMessageW(window_.hwnd(), WM_CLOSE, 0, 0);
                }
            }
        } else {
            WaitMessage();
        }
    }
}

void Application::runSelfTestStep(uint32_t frame) {
    // Frames 1-125 cover the milestone 1 criteria: swapchain recreation across
    // resize, maximise, minimise and restore.
    switch (frame) {
        case 30:
            log::info("Self test: resize to 1000x700");
            window_.resizeClientArea(1000, 700);
            return;
        case 60:
            log::info("Self test: resize to 1600x900");
            window_.resizeClientArea(1600, 900);
            return;
        case 90:
            log::info("Self test: maximise");
            ShowWindow(window_.hwnd(), SW_MAXIMIZE);
            return;
        case 110:
            log::info("Self test: minimise");
            ShowWindow(window_.hwnd(), SW_MINIMIZE);
            return;
        case 125:
            log::info("Self test: restore");
            ShowWindow(window_.hwnd(), SW_RESTORE);
            return;
        case 140:
            log::info("Self test: pan and palette cycle");
            viewport_.panByPixels(60.0, -40.0);
            setPalette(1);
            onViewportChanged();
            return;
        case 150:
            log::info("Self test: jump to seahorse valley and begin zooming");
            setPalette(0);
            viewport_.setCenter(kSeahorseReal, kSeahorseImag);
            onViewportChanged();
            return;
        default:
            break;
    }

    // Frames 151-250: one wheel notch per frame toward 1e13+ magnification,
    // which is the milestone 2 zoom-depth criterion.
    if (frame > 150 && frame <= 250) {
        uint32_t width = 0;
        uint32_t height = 0;
        window_.fractalSize(width, height);
        viewport_.zoomAtPixel(static_cast<double>(width) * 0.5,
                              static_cast<double>(height) * 0.5, 1.0);
        onViewportChanged();
        return;
    }

    if (frame == 251) {
        const double magnification = viewport_.magnification();
        const int limbs = viewport_.requiredLimbs();
        log::info("Self test: magnification {:.3e}, precision {} bits ({} limbs)", magnification,
                  viewport_.requiredPrecisionBits(), limbs);
        log::info("Self test: centre {}", viewport_.centerXString(40));

        if (magnification < 1e13) {
            log::error("Self test: expected magnification >= 1e13, got {:.3e}", magnification);
            selfTestFailed_ = true;
        }
        if (limbs < 3) {
            log::error("Self test: expected precision to have grown past 2 limbs, got {}", limbs);
            selfTestFailed_ = true;
        }
        return;
    }

    // Frames 252-262 cover the milestone 3 criteria: the commands the menu,
    // accelerators and panel buttons all route through.
    switch (frame) {
        case 252: {
            // The location has to survive a full-precision round trip, or a deep
            // zoom can never be revisited (design review §10 P2).
            const int digits = viewport_.requiredDecimalDigits();
            const std::string centre = viewport_.centerXString(digits);
            const double magnification = viewport_.magnification();
            log::info("Self test: location text is {} digits: {}", digits, centre);
            if (digits < 16) {
                log::error("Self test: expected >= 16 decimal digits at 1e13+, got {}", digits);
                selfTestFailed_ = true;
            }

            Viewport restored;
            restored.setPixelSize(1280, 800);
            restored.setMagnification(magnification);
            restored.setCenter(centre, viewport_.centerYString(digits));
            if (restored.centerXString(digits) != centre) {
                log::error("Self test: centre did not round-trip; got {}",
                           restored.centerXString(digits));
                selfTestFailed_ = true;
            }
            return;
        }

        case 254:
            log::info("Self test: palette command");
            onCommand(kCmdPaletteFirst + 2);
            if (renderer_.palette() != 2) {
                log::error("Self test: palette command did not take effect");
                selfTestFailed_ = true;
            }
            return;

        case 256: {
            const int before = viewport_.maxIterations();
            log::info("Self test: increase iterations from {}", before);
            onCommand(kCmdIncreaseIterations);
            if (viewport_.maxIterations() != before * 2) {
                log::error("Self test: expected {} iterations, got {}", before * 2,
                           viewport_.maxIterations());
                selfTestFailed_ = true;
            }
            return;
        }

        case 258:
            log::info("Self test: copy location");
            onCommand(kCmdCopyLocation);
            if (locationText().find(L"mag =") == std::wstring::npos) {
                log::error("Self test: location text is missing its magnification");
                selfTestFailed_ = true;
            }
            return;

        case 260:
            log::info("Self test: reset view");
            onCommand(kCmdResetView);
            if (std::abs(viewport_.magnification() - 1.0) > 1e-9) {
                log::error("Self test: expected magnification 1 after reset, got {:.3e}",
                           viewport_.magnification());
                selfTestFailed_ = true;
            }
            if (viewport_.maxIterations() != 512) {
                log::error("Self test: expected 512 iterations after reset, got {}",
                           viewport_.maxIterations());
                selfTestFailed_ = true;
            }
            return;

        default:
            break;
    }
}

}  // namespace mex
