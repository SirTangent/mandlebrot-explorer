#pragma once

#include <windows.h>

#include <string>
#include <vector>

namespace mex {

// Builds the menu bar and accelerator table in code, so there is no resource
// script to keep in sync with Commands.h.
class MenuBuilder {
public:
    MenuBuilder() = default;
    ~MenuBuilder();

    MenuBuilder(const MenuBuilder&) = delete;
    MenuBuilder& operator=(const MenuBuilder&) = delete;

    // Built before the window exists so CreateWindowEx can take the menu and
    // AdjustWindowRect can account for its height.
    HMENU build(const std::vector<std::wstring>& paletteNames);

    void setPalette(int index);

    HACCEL accelerators() const { return accelerators_; }
    HMENU menu() const { return menu_; }

private:
    HMENU menu_ = nullptr;
    HMENU paletteMenu_ = nullptr;
    HACCEL accelerators_ = nullptr;
    int paletteCount_ = 0;
    bool attached_ = false;
};

}  // namespace mex
