#pragma once

#include <windows.h>

#include <string>
#include <string_view>

namespace mex::ui {

// Device-independent pixels to physical pixels for a given window DPI.
int scale(int value, UINT dpi);

// The shell's message font at the given DPI. The caller owns the handle.
HFONT createFont(UINT dpi);

// Applies a font to a window and every descendant, so a DPI change is one call.
void applyFont(HWND window, HFONT font);

// Places `window` centred over `owner`, clamped to that monitor's work area.
void centerOver(HWND window, HWND owner);

std::wstring textOf(HWND window);

bool copyToClipboard(HWND owner, const std::wstring& text);

// Empty when the clipboard holds no text, or cannot be opened.
std::wstring readClipboardText(HWND owner);

std::wstring widen(std::string_view text);
std::string narrow(std::wstring_view text);

}  // namespace mex::ui
