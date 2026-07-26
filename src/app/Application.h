#pragma once

#include <windows.h>

#include <cstdint>
#include <string>

#include "app/InputController.h"
#include "math/Viewport.h"
#include "platform/MainWindow.h"
#include "render/RenderEngine.h"

namespace mex {

struct AppOptions {
    // --selftest[=N]: render N frames, exercise a scripted resize and deep-zoom
    // sequence, then exit. Exit code is non-zero on any validation error or
    // failed check.
    bool selfTest = false;
    uint32_t selfTestFrames = 260;

    // --goto=<real>,<imag>,<magnification>: open directly at a location. The
    // precursor to the Go-to-location dialog (design review §10 P2).
    bool hasStartLocation = false;
    std::string startReal;
    std::string startImag;
    double startMagnification = 1.0;
    int startIterations = 0;  // 0 keeps the default.

    // --capture=<path.bmp>: render a few frames, read the swapchain back to that
    // file, then exit. Deterministic verification without screen scraping.
    std::string capturePath;
};

class Application {
public:
    int run(HINSTANCE instance, int showCommand, const AppOptions& options);

private:
    void pumpAndRender(const AppOptions& options);
    void runSelfTestStep(uint32_t frame);
    void onViewportChanged();
    void onKeyDown(int virtualKey);
    void pushViewToRenderer();

    MainWindow window_;
    RenderEngine renderer_;
    Viewport viewport_;
    InputController input_;

    bool needsRedraw_ = true;
    bool viewDirty_ = true;
    bool quitRequested_ = false;
    bool selfTestFailed_ = false;
    uint32_t captureFrame_ = 0;
};

}  // namespace mex
