#pragma once

namespace mex {

// Menu and accelerator command identifiers. The range starts above the standard
// IDOK/IDCANCEL values so the dialogs can share the same WM_COMMAND plumbing.
enum Command : int {
    kCmdSaveImage = 100,
    kCmdExit,
    kCmdResetView,
    kCmdGotoLocation,
    kCmdCopyLocation,
    kCmdPasteLocation,
    kCmdIncreaseIterations,
    kCmdDecreaseIterations,
    kCmdAbout,

    // kCmdPaletteFirst + palette index. PaletteLut lives in the render layer, so
    // the platform layer only ever sees an index and a display name.
    kCmdPaletteFirst = 200,
    kCmdPaletteLast = 299,
};

// Child-control identifiers inside the control panel.
enum ControlId : int {
    kCtrlIterationSlider = 300,
    kCtrlIterationEdit,
    kCtrlPaletteCombo,
    kCtrlResetButton,
    kCtrlGotoButton,
    kCtrlSaveButton,
};

}  // namespace mex
