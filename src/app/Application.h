#pragma once

#include <windows.h>

#include <cstdint>
#include <string>

#include <memory>

#include "app/InputController.h"
#include "math/OrbitWorker.h"
#include "math/ReferenceOrbit.h"
#include "math/Viewport.h"
#include "platform/MainWindow.h"
#include "render/RenderEngine.h"
#include "util/LocationText.h"

namespace mex {

struct AppOptions {
    // --selftest[=N]: render N frames, exercise a scripted resize, deep-zoom and
    // UI-command sequence, then exit. Exit code is non-zero on any validation
    // error or failed check.
    bool selfTest = false;
    uint32_t selfTestFrames = 290;

    // --goto=<real>,<imag>,<magnification>: open directly at a location. The
    // command-line twin of the Go-to-location dialog (design review §10 P2).
    bool hasStartLocation = false;
    std::string startReal;
    std::string startImag;
    double startMagnification = 1.0;
    int startIterations = 0;  // 0 keeps the default.

    // --capture=<path.bmp>: render a few frames, read the swapchain back to that
    // file, then exit. Deterministic verification without screen scraping.
    std::string capturePath;

    // --capture-window=<path.bmp>: same idea for the Win32 chrome, via
    // PrintWindow. Verifies the control layout rather than the fractal.
    std::string captureWindowPath;

    // --capture-dialog=<path.bmp>: opens the Go-to-location dialog, photographs
    // it, and dismisses it.
    std::string captureDialogPath;
};

class Application {
public:
    int run(HINSTANCE instance, int showCommand, const AppOptions& options);

private:
    void pumpAndRender(const AppOptions& options);
    void runSelfTestStep(uint32_t frame);
    void checkOrbitAtDepth(const char* label, int expectedLimbs);
    void onViewportChanged();
    void onKeyDown(int virtualKey);
    void onCommand(int commandId);
    void pushViewToRenderer();

    // Reference-orbit lifecycle. The current orbit is kept until a replacement
    // arrives, so panning and zooming stay live while one computes.
    bool orbitUsable() const;
    void requestOrbitIfNeeded();
    void onOrbitReady();

    void setIterations(int iterations);
    void setPalette(int index);
    void resetView();
    void promptForLocation();
    void copyLocation();
    void pasteLocation();
    void applyLocation(const LocationValues& values);
    LocationValues currentLocation() const;
    void showAbout();
    void saveImage();
    void servicePendingSave();
    void captureChrome(const std::string& path);
    void captureDialog(const std::string& path);
    bool captureTo(HWND target, const std::string& path);

    // Full-precision, human-readable description of where the view is.
    std::wstring locationText() const;
    void syncControls();
    void updateStatus();

    MainWindow window_;
    RenderEngine renderer_;
    Viewport viewport_;
    InputController input_;

    std::unique_ptr<OrbitWorker> orbitWorker_;
    ReferenceOrbit orbit_;
    bool orbitPending_ = false;
    uint64_t orbitRequestGeneration_ = 0;
    uint64_t orbitsComputed_ = 0;

    bool needsRedraw_ = true;
    bool viewDirty_ = true;
    bool statusDirty_ = true;
    bool quitRequested_ = false;
    bool selfTestFailed_ = false;

    // Save Image and --capture share one readback path; the CLI form also quits
    // once the file is on disk.
    std::wstring pendingSavePath_;
    std::wstring lastSavePath_ = L"mandelbrot.bmp";
    bool quitAfterSave_ = false;
    bool cliCaptureStarted_ = false;
    uint32_t captureFrame_ = 0;
    uint32_t chromeFrame_ = 0;

    std::wstring message_;
};

}  // namespace mex
