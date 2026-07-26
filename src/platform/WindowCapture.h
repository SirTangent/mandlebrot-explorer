#pragma once

#include <windows.h>

#include <cstdint>
#include <vector>

namespace mex {

// Grabs a top-level window's own pixels through PrintWindow, so verification
// does not depend on what happens to be in front of it on screen. This captures
// the Win32 chrome; the Vulkan child renders through the presentation engine and
// comes back blank, which is what --capture is for.
bool captureWindow(HWND hwnd, std::vector<uint8_t>& bgra, uint32_t& width, uint32_t& height);

}  // namespace mex
