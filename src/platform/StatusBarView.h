#pragma once

#include <windows.h>

#include <string>

namespace mex {

// The status bar along the bottom (design §4). Parts are fixed so the
// application can address them by name.
class StatusBarView {
public:
    enum Part : int {
        kPartReal = 0,
        kPartImag,
        kPartZoom,
        kPartIterations,
        kPartMessage,
        kPartCount,
    };

    StatusBarView() = default;
    ~StatusBarView();

    StatusBarView(const StatusBarView&) = delete;
    StatusBarView& operator=(const StatusBarView&) = delete;

    void create(HINSTANCE instance, HWND parent, UINT dpi);
    void updateDpi(UINT dpi);

    // Re-runs the control's own sizing and recomputes the part widths.
    void relayout(int clientWidth);

    int height() const;
    void setText(Part part, const std::wstring& text);

    HWND hwnd() const { return hwnd_; }

private:
    HWND hwnd_ = nullptr;
    HFONT font_ = nullptr;
    UINT dpi_ = USER_DEFAULT_SCREEN_DPI;
};

}  // namespace mex
