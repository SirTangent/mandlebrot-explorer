#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace mex {

// Minimal 32-bit BMP writer used to dump frames for verification and for the
// Save Image command. Milestone 6 adds PNG through WIC; this stays as a
// dependency-free path that works even before COM is initialised.
bool writeBmp(const std::string& path, const std::vector<uint8_t>& bgra, uint32_t width,
              uint32_t height);

// Wide overload, because a path chosen in the Save As dialog can contain
// characters the active code page cannot represent.
bool writeBmp(const std::wstring& path, const std::vector<uint8_t>& bgra, uint32_t width,
              uint32_t height);

}  // namespace mex
