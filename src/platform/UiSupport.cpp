#include "platform/UiSupport.h"

#include <algorithm>
#include <vector>

namespace mex::ui {

int scale(int value, UINT dpi) {
    return MulDiv(value, static_cast<int>(dpi), USER_DEFAULT_SCREEN_DPI);
}

HFONT createFont(UINT dpi) {
    NONCLIENTMETRICSW metrics{};
    metrics.cbSize = sizeof(metrics);
    if (SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0, dpi)) {
        return CreateFontIndirectW(&metrics.lfMessageFont);
    }
    // Falling back to the stock GUI font keeps the controls legible; it just is
    // not DPI-scaled.
    return static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));
}

void applyFont(HWND window, HFONT font) {
    if (!window || !font) {
        return;
    }
    SendMessageW(window, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
    EnumChildWindows(
        window,
        [](HWND child, LPARAM parameter) -> BOOL {
            SendMessageW(child, WM_SETFONT, static_cast<WPARAM>(parameter), TRUE);
            return TRUE;
        },
        reinterpret_cast<LPARAM>(font));
}

void centerOver(HWND window, HWND owner) {
    RECT self{};
    if (!window || !GetWindowRect(window, &self)) {
        return;
    }
    const int width = self.right - self.left;
    const int height = self.bottom - self.top;

    RECT anchor{};
    if (!owner || !GetWindowRect(owner, &anchor)) {
        anchor = self;
    }
    int x = anchor.left + ((anchor.right - anchor.left) - width) / 2;
    int y = anchor.top + ((anchor.bottom - anchor.top) - height) / 2;

    MONITORINFO monitor{};
    monitor.cbSize = sizeof(monitor);
    if (GetMonitorInfoW(MonitorFromWindow(owner ? owner : window, MONITOR_DEFAULTTONEAREST),
                        &monitor)) {
        x = std::clamp(x, static_cast<int>(monitor.rcWork.left),
                       static_cast<int>(monitor.rcWork.right) - width);
        y = std::clamp(y, static_cast<int>(monitor.rcWork.top),
                       static_cast<int>(monitor.rcWork.bottom) - height);
    }
    SetWindowPos(window, nullptr, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

std::wstring textOf(HWND window) {
    if (!window) {
        return {};
    }
    const int length = GetWindowTextLengthW(window);
    if (length <= 0) {
        return {};
    }
    std::wstring text(static_cast<size_t>(length), L'\0');
    const int copied = GetWindowTextW(window, text.data(), length + 1);
    text.resize(static_cast<size_t>(std::max(copied, 0)));
    return text;
}

bool copyToClipboard(HWND owner, const std::wstring& text) {
    if (!OpenClipboard(owner)) {
        return false;
    }
    bool ok = false;
    if (EmptyClipboard()) {
        const size_t bytes = (text.size() + 1) * sizeof(wchar_t);
        if (HGLOBAL handle = GlobalAlloc(GMEM_MOVEABLE, bytes)) {
            if (void* target = GlobalLock(handle)) {
                memcpy(target, text.c_str(), bytes);
                GlobalUnlock(handle);
                ok = SetClipboardData(CF_UNICODETEXT, handle) != nullptr;
            }
            if (!ok) {
                GlobalFree(handle);
            }
        }
    }
    CloseClipboard();
    return ok;
}

std::wstring readClipboardText(HWND owner) {
    if (!IsClipboardFormatAvailable(CF_UNICODETEXT) || !OpenClipboard(owner)) {
        return {};
    }
    std::wstring text;
    if (HANDLE handle = GetClipboardData(CF_UNICODETEXT)) {
        if (const auto* source = static_cast<const wchar_t*>(GlobalLock(handle))) {
            text.assign(source);
            GlobalUnlock(handle);
        }
    }
    CloseClipboard();
    return text;
}

std::wstring widen(std::string_view text) {
    if (text.empty()) {
        return {};
    }
    const int length = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                                           nullptr, 0);
    if (length <= 0) {
        return {};
    }
    std::wstring result(static_cast<size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), result.data(),
                        length);
    return result;
}

std::string narrow(std::wstring_view text) {
    if (text.empty()) {
        return {};
    }
    const int length = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                                           nullptr, 0, nullptr, nullptr);
    if (length <= 0) {
        return {};
    }
    std::string result(static_cast<size_t>(length), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), result.data(),
                        length, nullptr, nullptr);
    return result;
}

}  // namespace mex::ui
