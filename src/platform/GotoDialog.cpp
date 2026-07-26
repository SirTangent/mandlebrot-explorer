#include "platform/GotoDialog.h"

#include <stdexcept>
#include <vector>

#include "platform/UiSupport.h"

namespace mex {
namespace {

constexpr const wchar_t* kDialogClass = L"MandelbrotExplorerGotoDialog";

constexpr int kIdReal = 1001;
constexpr int kIdImag = 1002;
constexpr int kIdMagnification = 1003;
constexpr int kIdIterations = 1004;
constexpr int kIdPaste = 1005;

// Logical geometry.
constexpr int kPad = 14;
constexpr int kLabelWidth = 112;
constexpr int kFieldWidth = 372;
constexpr int kRowHeight = 24;
constexpr int kRowGap = 10;
constexpr int kButtonWidth = 92;
constexpr int kButtonHeight = 28;
constexpr int kClientWidth = kPad * 2 + kLabelWidth + 8 + kFieldWidth;
constexpr int kClientHeight = kPad * 2 + 4 * (kRowHeight + kRowGap) + kButtonHeight + 4;

struct DialogState {
    HFONT font = nullptr;
    HWND real = nullptr;
    HWND imag = nullptr;
    HWND magnification = nullptr;
    HWND iterations = nullptr;
    bool running = true;
    bool accepted = false;
};

LRESULT CALLBACK dialogProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    auto* state = reinterpret_cast<DialogState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (message) {
        case WM_COMMAND:
            if (state) {
                const int id = LOWORD(wParam);
                if (id == IDOK) {
                    state->accepted = true;
                    state->running = false;
                    return 0;
                }
                if (id == IDCANCEL) {
                    state->running = false;
                    return 0;
                }
                if (id == kIdPaste) {
                    // Fills the fields rather than accepting outright, so a
                    // pasted location can be checked or adjusted before the jump.
                    LocationValues pasted;
                    if (parseLocationText(ui::readClipboardText(hwnd), pasted)) {
                        SetWindowTextW(state->real, pasted.real.c_str());
                        SetWindowTextW(state->imag, pasted.imag.c_str());
                        if (!pasted.magnification.empty()) {
                            SetWindowTextW(state->magnification, pasted.magnification.c_str());
                        }
                        if (pasted.iterations > 0) {
                            SetWindowTextW(state->iterations,
                                           std::to_wstring(pasted.iterations).c_str());
                        }
                    } else {
                        MessageBoxW(hwnd,
                                    L"The clipboard does not contain a location.\r\n\r\n"
                                    L"Copy one with View → Copy Location, or paste text "
                                    L"containing re / im / mag / iter values.",
                                    L"Go to Location", MB_ICONINFORMATION | MB_OK);
                    }
                    return 0;
                }
            }
            break;

        case WM_CLOSE:
            if (state) {
                state->running = false;
            }
            return 0;

        default:
            break;
    }
    return DefWindowProcW(hwnd, message, wParam, lParam);
}

void registerClass(HINSTANCE instance) {
    static bool registered = false;
    if (registered) {
        return;
    }
    WNDCLASSEXW dialogClass{};
    dialogClass.cbSize = sizeof(dialogClass);
    dialogClass.lpfnWndProc = &dialogProc;
    dialogClass.hInstance = instance;
    dialogClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    dialogClass.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    dialogClass.lpszClassName = kDialogClass;
    if (!RegisterClassExW(&dialogClass)) {
        throw std::runtime_error("RegisterClassExW failed for the go-to dialog class.");
    }
    registered = true;
}

}  // namespace

bool showGotoDialog(HINSTANCE instance, HWND owner, LocationValues& values,
                    const std::function<void(HWND)>& onShown) {
    registerClass(instance);

    const UINT dpi = owner ? GetDpiForWindow(owner) : GetDpiForSystem();
    const DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU;

    RECT outer{0, 0, ui::scale(kClientWidth, dpi), ui::scale(kClientHeight, dpi)};
    AdjustWindowRectExForDpi(&outer, style, FALSE, WS_EX_DLGMODALFRAME, dpi);

    DialogState state;
    HWND hwnd = CreateWindowExW(WS_EX_DLGMODALFRAME, kDialogClass, L"Go to Location", style,
                                CW_USEDEFAULT, CW_USEDEFAULT, outer.right - outer.left,
                                outer.bottom - outer.top, owner, nullptr, instance, nullptr);
    if (!hwnd) {
        return false;
    }
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&state));

    int y = ui::scale(kPad, dpi);
    const int labelX = ui::scale(kPad, dpi);
    const int fieldX = ui::scale(kPad + kLabelWidth + 8, dpi);
    const int labelWidth = ui::scale(kLabelWidth, dpi);
    const int fieldWidth = ui::scale(kFieldWidth, dpi);
    const int rowHeight = ui::scale(kRowHeight, dpi);

    const auto addRow = [&](const wchar_t* caption, const std::wstring& text, int id,
                            DWORD extraStyle) {
        CreateWindowExW(0, L"STATIC", caption, WS_CHILD | WS_VISIBLE | SS_LEFT, labelX,
                        y + ui::scale(4, dpi), labelWidth, rowHeight, hwnd, nullptr, instance,
                        nullptr);
        HWND edit = CreateWindowExW(0, L"EDIT", text.c_str(),
                                    WS_CHILD | WS_VISIBLE | WS_BORDER | WS_TABSTOP | ES_LEFT |
                                        ES_AUTOHSCROLL | extraStyle,
                                    fieldX, y, fieldWidth, rowHeight, hwnd,
                                    reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), instance,
                                    nullptr);
        y += rowHeight + ui::scale(kRowGap, dpi);
        return edit;
    };

    state.real = addRow(L"Real:", values.real, kIdReal, 0);
    state.imag = addRow(L"Imaginary:", values.imag, kIdImag, 0);
    state.magnification = addRow(L"Magnification:", values.magnification, kIdMagnification, 0);
    state.iterations =
        addRow(L"Max iterations:", std::to_wstring(values.iterations), kIdIterations, ES_NUMBER);

    const int buttonY = ui::scale(kClientHeight - kPad - kButtonHeight, dpi);
    const int buttonWidth = ui::scale(kButtonWidth, dpi);
    const int buttonHeight = ui::scale(kButtonHeight, dpi);
    const int cancelX = ui::scale(kClientWidth - kPad - kButtonWidth, dpi);
    const int okX = cancelX - buttonWidth - ui::scale(8, dpi);

    CreateWindowExW(0, L"BUTTON", L"Paste", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                    ui::scale(kPad, dpi), buttonY, buttonWidth, buttonHeight, hwnd,
                    reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdPaste)), instance, nullptr);
    CreateWindowExW(0, L"BUTTON", L"Go", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON, okX,
                    buttonY, buttonWidth, buttonHeight, hwnd,
                    reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDOK)), instance, nullptr);
    CreateWindowExW(0, L"BUTTON", L"Cancel", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                    cancelX, buttonY, buttonWidth, buttonHeight, hwnd,
                    reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDCANCEL)), instance, nullptr);

    state.font = ui::createFont(dpi);
    ui::applyFont(hwnd, state.font);

    ui::centerOver(hwnd, owner);
    EnableWindow(owner, FALSE);
    ShowWindow(hwnd, SW_SHOW);
    SetFocus(state.real);
    SendMessageW(state.real, EM_SETSEL, 0, -1);
    UpdateWindow(hwnd);
    if (onShown) {
        onShown(hwnd);
    }

    // A modal loop of our own: the dialog is a plain popup, so IsDialogMessage
    // supplies tab navigation while Enter and Escape are mapped by hand
    // (DefWindowProc does not implement the dialog manager's default-button
    // handling).
    MSG message{};
    while (state.running && GetMessageW(&message, nullptr, 0, 0)) {
        if (message.message == WM_QUIT) {
            PostQuitMessage(static_cast<int>(message.wParam));
            break;
        }
        const bool ours = message.hwnd == hwnd || IsChild(hwnd, message.hwnd);
        if (ours && message.message == WM_KEYDOWN &&
            (message.wParam == VK_RETURN || message.wParam == VK_ESCAPE)) {
            SendMessageW(hwnd, WM_COMMAND, message.wParam == VK_RETURN ? IDOK : IDCANCEL, 0);
            continue;
        }
        if (!IsDialogMessageW(hwnd, &message)) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
    }

    if (state.accepted) {
        values.real = ui::textOf(state.real);
        values.imag = ui::textOf(state.imag);
        values.magnification = ui::textOf(state.magnification);
        values.iterations = static_cast<int>(std::wcstol(ui::textOf(state.iterations).c_str(),
                                                         nullptr, 10));
    }

    EnableWindow(owner, TRUE);
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
    DestroyWindow(hwnd);
    if (state.font) {
        DeleteObject(state.font);
    }
    if (owner) {
        SetActiveWindow(owner);
    }
    return state.accepted;
}

}  // namespace mex
