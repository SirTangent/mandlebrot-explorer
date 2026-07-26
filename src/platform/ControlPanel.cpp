#include "platform/ControlPanel.h"

#include <commctrl.h>

#include <algorithm>
#include <cmath>
#include <stdexcept>

#include "platform/Commands.h"
#include "platform/UiSupport.h"

namespace mex {
namespace {

constexpr const wchar_t* kPanelClass = L"MandelbrotExplorerPanel";

// The slider is logarithmic: iteration counts span five orders of magnitude, so
// a linear scale would spend most of its travel in the range nobody wants.
constexpr int kMinIterations = 32;
constexpr int kMaxIterations = 1048576;
constexpr int kTicksPerOctave = 16;
constexpr int kSliderRange = 15 * kTicksPerOctave;  // 32 << 15 == 1048576

int sliderFromIterations(int iterations) {
    const double clamped = std::clamp(static_cast<double>(iterations),
                                      static_cast<double>(kMinIterations),
                                      static_cast<double>(kMaxIterations));
    const double octaves = std::log2(clamped / static_cast<double>(kMinIterations));
    return std::clamp(static_cast<int>(std::lround(octaves * kTicksPerOctave)), 0, kSliderRange);
}

int iterationsFromSlider(int position) {
    const double octaves =
        static_cast<double>(std::clamp(position, 0, kSliderRange)) / kTicksPerOctave;
    const double value = static_cast<double>(kMinIterations) * std::exp2(octaves);
    return std::clamp(static_cast<int>(std::lround(value)), kMinIterations, kMaxIterations);
}

}  // namespace

ControlPanel::~ControlPanel() {
    if (font_) {
        DeleteObject(font_);
        font_ = nullptr;
    }
}

LRESULT CALLBACK ControlPanel::procThunk(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    ControlPanel* self = nullptr;
    if (message == WM_NCCREATE) {
        auto* create = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = static_cast<ControlPanel*>(create->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    } else {
        self = reinterpret_cast<ControlPanel*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self) {
        return self->proc(hwnd, message, wParam, lParam);
    }
    return DefWindowProcW(hwnd, message, wParam, lParam);
}

void ControlPanel::create(HINSTANCE instance, HWND parent, UINT dpi, PanelCallbacks callbacks) {
    instance_ = instance;
    dpi_ = dpi;
    callbacks_ = std::move(callbacks);

    static bool registered = false;
    if (!registered) {
        WNDCLASSEXW panelClass{};
        panelClass.cbSize = sizeof(panelClass);
        panelClass.lpfnWndProc = &ControlPanel::procThunk;
        panelClass.hInstance = instance;
        panelClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        panelClass.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
        panelClass.lpszClassName = kPanelClass;
        if (!RegisterClassExW(&panelClass)) {
            throw std::runtime_error("RegisterClassExW failed for the control panel class.");
        }
        registered = true;
    }

    hwnd_ = CreateWindowExW(WS_EX_CONTROLPARENT, kPanelClass, L"", WS_CHILD | WS_VISIBLE, 0, 0, 1, 1,
                            parent, nullptr, instance, this);
    if (!hwnd_) {
        throw std::runtime_error("CreateWindowExW failed for the control panel.");
    }

    const auto child = [&](const wchar_t* className, const wchar_t* text, DWORD style, int id) {
        HWND control = CreateWindowExW(0, className, text, WS_CHILD | WS_VISIBLE | style, 0, 0, 1, 1,
                                       hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                                       instance, nullptr);
        if (!control) {
            throw std::runtime_error("CreateWindowExW failed for a control panel child.");
        }
        return control;
    };

    iterationLabel_ = child(L"STATIC", L"Max iterations", SS_LEFT, -1);
    iterationSlider_ = child(TRACKBAR_CLASSW, L"", TBS_HORZ | TBS_NOTICKS | WS_TABSTOP,
                             kCtrlIterationSlider);
    iterationEdit_ = child(L"EDIT", L"", ES_LEFT | ES_NUMBER | ES_AUTOHSCROLL | WS_BORDER |
                                             WS_TABSTOP,
                           kCtrlIterationEdit);
    paletteLabel_ = child(L"STATIC", L"Palette", SS_LEFT, -1);
    paletteCombo_ = child(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP,
                          kCtrlPaletteCombo);
    resetButton_ = child(L"BUTTON", L"Reset View", BS_PUSHBUTTON | WS_TABSTOP, kCtrlResetButton);
    gotoButton_ = child(L"BUTTON", L"Go to Location…", BS_PUSHBUTTON | WS_TABSTOP,
                        kCtrlGotoButton);
    saveButton_ = child(L"BUTTON", L"Save Image…", BS_PUSHBUTTON | WS_TABSTOP,
                        kCtrlSaveButton);

    SendMessageW(iterationSlider_, TBM_SETRANGE, TRUE, MAKELPARAM(0, kSliderRange));
    SendMessageW(iterationSlider_, TBM_SETPAGESIZE, 0, kTicksPerOctave);
    SendMessageW(iterationEdit_, EM_SETLIMITTEXT, 7, 0);

    // Enter has to be caught in the edit control itself: the panel is not a
    // dialog, so nothing else would commit the typed value (and the control
    // would beep at the unhandled return).
    SetWindowSubclass(iterationEdit_, &ControlPanel::editSubclass, 1,
                      reinterpret_cast<DWORD_PTR>(this));

    font_ = ui::createFont(dpi_);
    ui::applyFont(hwnd_, font_);
}

void ControlPanel::setPalettes(const std::vector<std::wstring>& names) {
    if (!paletteCombo_) {
        return;
    }
    updating_ = true;
    SendMessageW(paletteCombo_, CB_RESETCONTENT, 0, 0);
    for (const std::wstring& name : names) {
        SendMessageW(paletteCombo_, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(name.c_str()));
    }
    SendMessageW(paletteCombo_, CB_SETCURSEL, 0, 0);
    updating_ = false;
}

void ControlPanel::setIterations(int iterations) {
    if (!iterationSlider_) {
        return;
    }
    updating_ = true;
    SendMessageW(iterationSlider_, TBM_SETPOS, TRUE, sliderFromIterations(iterations));
    showIterations(iterations);
    updating_ = false;
}

void ControlPanel::setPalette(int index) {
    if (!paletteCombo_) {
        return;
    }
    updating_ = true;
    SendMessageW(paletteCombo_, CB_SETCURSEL, static_cast<WPARAM>(index), 0);
    updating_ = false;
}

void ControlPanel::showIterations(int iterations) {
    if (iterationEdit_) {
        SetWindowTextW(iterationEdit_, std::to_wstring(iterations).c_str());
    }
}

void ControlPanel::updateDpi(UINT dpi) {
    dpi_ = dpi;
    HFONT previous = font_;
    font_ = ui::createFont(dpi_);
    ui::applyFont(hwnd_, font_);
    if (previous) {
        DeleteObject(previous);
    }
    layout();
}

void ControlPanel::setBounds(const RECT& area) {
    if (!hwnd_) {
        return;
    }
    SetWindowPos(hwnd_, nullptr, area.left, area.top, std::max<LONG>(area.right - area.left, 0),
                 std::max<LONG>(area.bottom - area.top, 0), SWP_NOZORDER | SWP_NOACTIVATE);
    layout();
}

void ControlPanel::layout() {
    if (!hwnd_) {
        return;
    }
    RECT client{};
    GetClientRect(hwnd_, &client);

    const int pad = ui::scale(14, dpi_);
    const int width = std::max<int>(client.right - client.left - 2 * pad, ui::scale(40, dpi_));
    const int labelHeight = ui::scale(18, dpi_);
    const int rowHeight = ui::scale(26, dpi_);
    const int buttonHeight = ui::scale(30, dpi_);
    const int gap = ui::scale(10, dpi_);

    int y = pad;
    const auto place = [&](HWND control, int height, int extra = 0) {
        if (control) {
            SetWindowPos(control, nullptr, pad, y, width, height + extra,
                         SWP_NOZORDER | SWP_NOACTIVATE);
        }
        y += height + gap;
    };

    place(iterationLabel_, labelHeight);
    y -= gap / 2;
    place(iterationSlider_, rowHeight);
    place(iterationEdit_, rowHeight);
    y += gap;
    place(paletteLabel_, labelHeight);
    y -= gap / 2;
    // A combo box is created with the height of its dropped-down list, not of
    // the closed control, so the extra height is deliberate and does not count
    // toward the next row's position.
    place(paletteCombo_, rowHeight, ui::scale(180, dpi_));
    y += gap;
    place(resetButton_, buttonHeight);
    place(gotoButton_, buttonHeight);
    place(saveButton_, buttonHeight);
}

void ControlPanel::onSliderChanged(int scrollCode) {
    const int position =
        static_cast<int>(SendMessageW(iterationSlider_, TBM_GETPOS, 0, 0));
    const int iterations = iterationsFromSlider(position);
    showIterations(iterations);

    // While the thumb is being dragged only the number updates. Re-rendering on
    // every intermediate position would queue a full dispatch per mouse move.
    if (scrollCode == TB_THUMBTRACK || updating_) {
        return;
    }
    if (callbacks_.onIterations) {
        callbacks_.onIterations(iterations);
    }
}

void ControlPanel::commitIterationEdit() {
    if (!iterationEdit_ || updating_) {
        return;
    }
    const std::wstring text = ui::textOf(iterationEdit_);
    if (text.empty()) {
        return;
    }
    const long value = std::wcstol(text.c_str(), nullptr, 10);
    const int iterations =
        std::clamp(static_cast<int>(value), kMinIterations, kMaxIterations);
    setIterations(iterations);
    if (callbacks_.onIterations) {
        callbacks_.onIterations(iterations);
    }
}

LRESULT CALLBACK ControlPanel::editSubclass(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam,
                                            UINT_PTR, DWORD_PTR reference) {
    auto* self = reinterpret_cast<ControlPanel*>(reference);
    switch (message) {
        case WM_KEYDOWN:
            if (wParam == VK_RETURN && self) {
                self->commitIterationEdit();
                return 0;
            }
            break;

        case WM_CHAR:
            if (wParam == VK_RETURN) {
                return 0;  // Swallowed so the control does not beep.
            }
            break;

        case WM_NCDESTROY:
            RemoveWindowSubclass(hwnd, &ControlPanel::editSubclass, 1);
            break;

        default:
            break;
    }
    return DefSubclassProc(hwnd, message, wParam, lParam);
}

LRESULT ControlPanel::proc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
        case WM_COMMAND: {
            const int id = LOWORD(wParam);
            const int code = HIWORD(wParam);

            if (id == kCtrlIterationEdit && code == EN_KILLFOCUS) {
                commitIterationEdit();
                return 0;
            }
            if (id == kCtrlPaletteCombo && code == CBN_SELCHANGE) {
                const int index =
                    static_cast<int>(SendMessageW(paletteCombo_, CB_GETCURSEL, 0, 0));
                if (index >= 0 && !updating_ && callbacks_.onPalette) {
                    callbacks_.onPalette(index);
                }
                return 0;
            }
            if (code == BN_CLICKED && callbacks_.onCommand) {
                switch (id) {
                    case kCtrlResetButton:
                        callbacks_.onCommand(kCmdResetView);
                        return 0;
                    case kCtrlGotoButton:
                        callbacks_.onCommand(kCmdGotoLocation);
                        return 0;
                    case kCtrlSaveButton:
                        callbacks_.onCommand(kCmdSaveImage);
                        return 0;
                    default:
                        break;
                }
            }
            break;
        }

        case WM_HSCROLL:
            if (reinterpret_cast<HWND>(lParam) == iterationSlider_) {
                onSliderChanged(LOWORD(wParam));
                return 0;
            }
            break;

        default:
            break;
    }
    return DefWindowProcW(hwnd, message, wParam, lParam);
}

}  // namespace mex
