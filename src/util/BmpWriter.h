#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace mex {

// Minimal 32-bit BMP writer used to dump frames for verification. Milestone 6
// adds the user-facing PNG export through WIC; this stays as a dependency-free
// path that works even before COM is initialised.
bool writeBmp(const std::string& path, const std::vector<uint8_t>& bgra, uint32_t width,
              uint32_t height);

}  // namespace mex
