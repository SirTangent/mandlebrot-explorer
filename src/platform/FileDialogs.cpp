#include "platform/FileDialogs.h"

#include <commdlg.h>

#include <algorithm>
#include <array>

namespace mex {

bool saveImageDialog(HWND owner, std::wstring& path) {
    std::array<wchar_t, MAX_PATH> buffer{};
    if (!path.empty()) {
        const size_t count = std::min(path.size(), buffer.size() - 1);
        std::copy_n(path.begin(), count, buffer.begin());
    }

    OPENFILENAMEW options{};
    options.lStructSize = sizeof(options);
    options.hwndOwner = owner;
    options.lpstrFilter = L"Bitmap image (*.bmp)\0*.bmp\0All files (*.*)\0*.*\0";
    options.nFilterIndex = 1;
    options.lpstrFile = buffer.data();
    options.nMaxFile = static_cast<DWORD>(buffer.size());
    options.lpstrTitle = L"Save Image";
    options.lpstrDefExt = L"bmp";
    options.Flags = OFN_EXPLORER | OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;

    if (!GetSaveFileNameW(&options)) {
        return false;  // Cancelled, or the dialog failed; either way, no file.
    }
    path.assign(buffer.data());
    return !path.empty();
}

}  // namespace mex
