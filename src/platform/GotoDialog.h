#pragma once

#include <windows.h>

#include <functional>
#include <string>

#include "util/LocationText.h"

namespace mex {

// Shows the modal Go-to-location dialog seeded with `values`, and overwrites it
// with what the user entered. Returns false if the dialog was cancelled.
//
// `onShown` is a test seam: it is called with the dialog window once it is up
// but before the modal loop starts, which is how --capture-dialog photographs
// the layout and then dismisses it.
bool showGotoDialog(HINSTANCE instance, HWND owner, LocationValues& values,
                    const std::function<void(HWND)>& onShown = {});

}  // namespace mex
