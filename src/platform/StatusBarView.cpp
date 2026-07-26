#include "platform/StatusBarView.h"

#include <commctrl.h>

#include <algorithm>
#include <stdexcept>

#include "platform/UiSupport.h"

namespace mex {
namespace {

// Logical widths of the fixed parts; the message part takes what is left.
constexpr int kPartWidths[StatusBarView::kPartCount] = {230, 230, 130, 110, 0};

}  // namespace

StatusBarView::~StatusBarView() {
    if (font_) {
        DeleteObject(font_);
        font_ = nullptr;
    }
}

void StatusBarView::create(HINSTANCE instance, HWND parent, UINT dpi) {
    dpi_ = dpi;
    hwnd_ = CreateWindowExW(0, STATUSCLASSNAMEW, L"", WS_CHILD | WS_VISIBLE | SBARS_SIZEGRIP, 0, 0,
                            0, 0, parent, nullptr, instance, nullptr);
    if (!hwnd_) {
        throw std::runtime_error("CreateWindowExW failed for the status bar.");
    }
    font_ = ui::createFont(dpi_);
    SendMessageW(hwnd_, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);
}

void StatusBarView::updateDpi(UINT dpi) {
    dpi_ = dpi;
    HFONT previous = font_;
    font_ = ui::createFont(dpi_);
    if (hwnd_) {
        SendMessageW(hwnd_, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);
    }
    if (previous) {
        DeleteObject(previous);
    }
}

void StatusBarView::relayout(int clientWidth) {
    if (!hwnd_) {
        return;
    }
    // The status bar positions and sizes itself from the parent's client rect.
    SendMessageW(hwnd_, WM_SIZE, 0, 0);

    int edges[kPartCount]{};
    int x = 0;
    for (int i = 0; i < kPartCount; ++i) {
        if (i == kPartCount - 1) {
            edges[i] = -1;  // Last part runs to the right edge.
            break;
        }
        x += ui::scale(kPartWidths[i], dpi_);
        edges[i] = std::min(x, std::max(clientWidth - ui::scale(60, dpi_), 0));
    }
    SendMessageW(hwnd_, SB_SETPARTS, kPartCount, reinterpret_cast<LPARAM>(edges));
}

int StatusBarView::height() const {
    RECT rect{};
    if (hwnd_ && GetWindowRect(hwnd_, &rect)) {
        return static_cast<int>(rect.bottom - rect.top);
    }
    return 0;
}

void StatusBarView::setText(Part part, const std::wstring& text) {
    if (hwnd_) {
        SendMessageW(hwnd_, SB_SETTEXTW, static_cast<WPARAM>(part),
                     reinterpret_cast<LPARAM>(text.c_str()));
    }
}

}  // namespace mex
