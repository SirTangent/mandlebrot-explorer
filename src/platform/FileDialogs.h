#pragma once

#include <windows.h>

#include <string>

namespace mex {

// Common Save As dialog for the image export. Returns false when cancelled.
// Milestone 6 swaps the BMP filter for PNG once the WIC encoder lands.
bool saveImageDialog(HWND owner, std::wstring& path);

}  // namespace mex
