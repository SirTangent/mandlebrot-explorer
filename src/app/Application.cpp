#include "app/Application.h"

#include "render/PaletteLut.h"
#include "util/BmpWriter.h"
#include "util/Log.h"

#include <cmath>
#include <string>
#include <vector>

namespace mex {
namespace {

constexpr int kDefaultWidth = 1280;
constexpr int kDefaultHeight = 800;

// A boundary point deep enough to be worth zooming into during the self test.
constexpr const char* kSeahorseReal = "-0.743643887037158704752191506114774";
constexpr const char* kSeahorseImag = "0.131825904205311970493132056385139";

}  // namespace

int Application::run(HINSTANCE instance, int showCommand, const AppOptions& options) {
    try {
        WindowCallbacks callbacks;
        callbacks.onFractalResize = [this](uint32_t width, uint32_t height) {
            viewport_.setPixelSize(width, height);
            renderer_.resize(width, height);
            viewDirty_ = true;
            needsRedraw_ = true;
        };
        callbacks.onRedrawRequest = [this]() { needsRedraw_ = true; };
        callbacks.onMouseDown = [this](int x, int y) { input_.onMouseDown(x, y); };
        callbacks.onMouseMove = [this](int x, int y) { input_.onMouseMove(x, y); };
        callbacks.onMouseUp = [this]() { input_.onMouseUp(); };
        callbacks.onWheel = [this](int x, int y, int delta) { input_.onWheel(x, y, delta); };
        callbacks.onKeyDown = [this](int key) { onKeyDown(key); };

        window_.create(instance, L"Mandelbrot Explorer", kDefaultWidth, kDefaultHeight,
                       std::move(callbacks));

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

        const GpuInfo& gpu = renderer_.gpu();
        log::info("Renderer on {} (fp64 {})", gpu.name, gpu.shaderFloat64 ? "available" : "absent");
        log::info("Controls: drag to pan, wheel to zoom, R reset, P palette, +/- iterations");

        window_.show(showCommand);

        pumpAndRender(options);

        renderer_.destroy();
    } catch (const std::exception& error) {
        log::error("fatal: {}", error.what());
        const std::string message = error.what();
        const std::wstring wide(message.begin(), message.end());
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

void Application::onKeyDown(int virtualKey) {
    switch (virtualKey) {
        case 'R':
            viewport_.reset();
            onViewportChanged();
            break;
        case 'P':
            renderer_.setPalette((renderer_.palette() + 1) % PaletteLut::count());
            log::info("Palette: {}", PaletteLut::name(renderer_.palette()));
            needsRedraw_ = true;
            break;
        case VK_OEM_PLUS:
        case VK_ADD:
            viewport_.setMaxIterations(viewport_.maxIterations() * 2);
            log::info("Max iterations: {}", viewport_.maxIterations());
            onViewportChanged();
            break;
        case VK_OEM_MINUS:
        case VK_SUBTRACT:
            viewport_.setMaxIterations(viewport_.maxIterations() / 2);
            log::info("Max iterations: {}", viewport_.maxIterations());
            onViewportChanged();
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
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        if (quitRequested_) {
            break;
        }

        if (viewDirty_) {
            pushViewToRenderer();
        }

        // The self test drives frames continuously; interactive runs render only
        // when something invalidated the view. Milestone 4 adds "tiles pending"
        // as a second reason to stay in this branch.
        if (options.selfTest || needsRedraw_ || !options.capturePath.empty()) {
            if (renderer_.renderFrame()) {
                needsRedraw_ = false;
            }

            if (!options.capturePath.empty()) {
                ++captureFrame_;
                std::vector<uint8_t> pixels;
                uint32_t width = 0;
                uint32_t height = 0;
                if (renderer_.takeCapture(pixels, width, height)) {
                    if (writeBmp(options.capturePath, pixels, width, height)) {
                        log::info("Captured {}x{} to {}", width, height, options.capturePath);
                    } else {
                        log::error("Writing {} failed", options.capturePath);
                        selfTestFailed_ = true;
                    }
                    PostMessageW(window_.hwnd(), WM_CLOSE, 0, 0);
                } else if (captureFrame_ == 5) {
                    // Give the swapchain and the first compute dispatch a few
                    // frames to settle, then ask for the readback.
                    renderer_.requestCapture();
                }
            }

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
            renderer_.setPalette(1);
            onViewportChanged();
            return;
        case 150:
            log::info("Self test: jump to seahorse valley and begin zooming");
            renderer_.setPalette(0);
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
    }
}

}  // namespace mex
