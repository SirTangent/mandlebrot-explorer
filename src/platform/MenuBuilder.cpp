#include "platform/MenuBuilder.h"

#include <iterator>
#include <stdexcept>

#include "platform/Commands.h"

namespace mex {

MenuBuilder::~MenuBuilder() {
    if (accelerators_) {
        DestroyAcceleratorTable(accelerators_);
        accelerators_ = nullptr;
    }
    // A menu attached to a window is destroyed with it; an orphan is ours.
    if (menu_ && !attached_) {
        DestroyMenu(menu_);
    }
    menu_ = nullptr;
}

HMENU MenuBuilder::build(const std::vector<std::wstring>& paletteNames) {
    menu_ = CreateMenu();
    if (!menu_) {
        throw std::runtime_error("CreateMenu failed.");
    }
    attached_ = true;  // Ownership passes to the window it is set on.

    HMENU fileMenu = CreatePopupMenu();
    AppendMenuW(fileMenu, MF_STRING, kCmdSaveImage, L"&Save Image…\tCtrl+S");
    AppendMenuW(fileMenu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(fileMenu, MF_STRING, kCmdExit, L"E&xit\tAlt+F4");
    AppendMenuW(menu_, MF_POPUP, reinterpret_cast<UINT_PTR>(fileMenu), L"&File");

    paletteMenu_ = CreatePopupMenu();
    paletteCount_ = static_cast<int>(paletteNames.size());
    for (int i = 0; i < paletteCount_; ++i) {
        AppendMenuW(paletteMenu_, MF_STRING, static_cast<UINT_PTR>(kCmdPaletteFirst + i),
                    paletteNames[static_cast<size_t>(i)].c_str());
    }
    if (paletteCount_ > 0) {
        CheckMenuRadioItem(paletteMenu_, 0, static_cast<UINT>(paletteCount_ - 1), 0, MF_BYPOSITION);
    }

    HMENU viewMenu = CreatePopupMenu();
    AppendMenuW(viewMenu, MF_STRING, kCmdResetView, L"&Reset View\tCtrl+0");
    AppendMenuW(viewMenu, MF_STRING, kCmdGotoLocation, L"&Go to Location…\tCtrl+G");
    AppendMenuW(viewMenu, MF_STRING, kCmdCopyLocation, L"&Copy Location\tCtrl+C");
    AppendMenuW(viewMenu, MF_STRING, kCmdPasteLocation, L"&Paste Location\tCtrl+V");
    AppendMenuW(viewMenu, MF_SEPARATOR, 0, nullptr);
    // The +/- keys are handled by the fractal view rather than the accelerator
    // table, so that typing into the iteration edit box is not intercepted.
    AppendMenuW(viewMenu, MF_STRING, kCmdIncreaseIterations, L"&Increase Iterations\t+");
    AppendMenuW(viewMenu, MF_STRING, kCmdDecreaseIterations, L"&Decrease Iterations\t-");
    AppendMenuW(viewMenu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(viewMenu, MF_POPUP, reinterpret_cast<UINT_PTR>(paletteMenu_), L"&Palette");
    AppendMenuW(menu_, MF_POPUP, reinterpret_cast<UINT_PTR>(viewMenu), L"&View");

    HMENU helpMenu = CreatePopupMenu();
    AppendMenuW(helpMenu, MF_STRING, kCmdAbout, L"&About\tF1");
    AppendMenuW(menu_, MF_POPUP, reinterpret_cast<UINT_PTR>(helpMenu), L"&Help");

    const ACCEL entries[] = {
        {FVIRTKEY | FCONTROL, 'S', kCmdSaveImage},
        {FVIRTKEY | FCONTROL, '0', kCmdResetView},
        {FVIRTKEY | FCONTROL, 'G', kCmdGotoLocation},
        {FVIRTKEY | FCONTROL, 'C', kCmdCopyLocation},
        {FVIRTKEY | FCONTROL, 'V', kCmdPasteLocation},
        {FVIRTKEY, VK_F1, kCmdAbout},
    };
    accelerators_ = CreateAcceleratorTableW(const_cast<ACCEL*>(entries),
                                            static_cast<int>(std::size(entries)));
    if (!accelerators_) {
        throw std::runtime_error("CreateAcceleratorTableW failed.");
    }
    return menu_;
}

void MenuBuilder::setPalette(int index) {
    if (!paletteMenu_ || paletteCount_ <= 0 || index < 0 || index >= paletteCount_) {
        return;
    }
    CheckMenuRadioItem(paletteMenu_, 0, static_cast<UINT>(paletteCount_ - 1),
                       static_cast<UINT>(index), MF_BYPOSITION);
}

}  // namespace mex
