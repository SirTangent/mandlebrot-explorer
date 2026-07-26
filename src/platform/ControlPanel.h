#pragma once

#include <windows.h>

#include <functional>
#include <string>
#include <vector>

namespace mex {

struct PanelCallbacks {
    std::function<void(int iterations)> onIterations;
    std::function<void(int paletteIndex)> onPalette;
    std::function<void(int commandId)> onCommand;
};

// The fixed-width control strip down the right edge (design §4). It owns a
// container child window so the common controls keep their native background
// while the fractal view stays dark.
class ControlPanel {
public:
    ControlPanel() = default;
    ~ControlPanel();

    ControlPanel(const ControlPanel&) = delete;
    ControlPanel& operator=(const ControlPanel&) = delete;

    void create(HINSTANCE instance, HWND parent, UINT dpi, PanelCallbacks callbacks);
    void setPalettes(const std::vector<std::wstring>& names);

    // Reflect application state into the controls. These do not fire callbacks
    // back, so the application stays the single source of truth.
    void setIterations(int iterations);
    void setPalette(int index);

    void updateDpi(UINT dpi);
    void setBounds(const RECT& area);

    // Panel width in device-independent pixels.
    static constexpr int kLogicalWidth = 224;

    HWND hwnd() const { return hwnd_; }

private:
    static LRESULT CALLBACK procThunk(HWND, UINT, WPARAM, LPARAM);
    static LRESULT CALLBACK editSubclass(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
    LRESULT proc(HWND, UINT, WPARAM, LPARAM);

    void layout();
    void onSliderChanged(int scrollCode);
    void commitIterationEdit();
    void showIterations(int iterations);

    HINSTANCE instance_ = nullptr;
    HWND hwnd_ = nullptr;
    HWND iterationLabel_ = nullptr;
    HWND iterationSlider_ = nullptr;
    HWND iterationEdit_ = nullptr;
    HWND paletteLabel_ = nullptr;
    HWND paletteCombo_ = nullptr;
    HWND resetButton_ = nullptr;
    HWND gotoButton_ = nullptr;
    HWND saveButton_ = nullptr;

    HFONT font_ = nullptr;
    UINT dpi_ = USER_DEFAULT_SCREEN_DPI;
    PanelCallbacks callbacks_;

    // Set while pushing application state into the controls, so the resulting
    // notifications do not bounce straight back out as user edits.
    bool updating_ = false;
};

}  // namespace mex
