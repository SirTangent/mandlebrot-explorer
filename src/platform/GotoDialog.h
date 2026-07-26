#pragma once

#include <windows.h>

#include <functional>
#include <string>

namespace mex {

// Full-precision location, as text. Decimal strings rather than numbers because
// a deep-zoom centre does not survive a round trip through double (design
// review §10 P2).
struct LocationValues {
    std::wstring real;
    std::wstring imag;
    std::wstring magnification;
    int iterations = 0;
};

// Shows the modal Go-to-location dialog seeded with `values`, and overwrites it
// with what the user entered. Returns false if the dialog was cancelled.
//
// `onShown` is a test seam: it is called with the dialog window once it is up
// but before the modal loop starts, which is how --capture-dialog photographs
// the layout and then dismisses it.
bool showGotoDialog(HINSTANCE instance, HWND owner, LocationValues& values,
                    const std::function<void(HWND)>& onShown = {});

}  // namespace mex
