#include "util/BmpWriter.h"

#include <cstdio>
#include <cstring>

namespace mex {
namespace {

#pragma pack(push, 1)
struct BmpFileHeader {
    uint16_t type = 0x4D42;  // "BM"
    uint32_t size = 0;
    uint16_t reserved1 = 0;
    uint16_t reserved2 = 0;
    uint32_t offset = 0;
};

struct BmpInfoHeader {
    uint32_t size = sizeof(BmpInfoHeader);
    int32_t width = 0;
    int32_t height = 0;
    uint16_t planes = 1;
    uint16_t bitCount = 32;
    uint32_t compression = 0;  // BI_RGB
    uint32_t imageSize = 0;
    int32_t xPixelsPerMeter = 2835;
    int32_t yPixelsPerMeter = 2835;
    uint32_t colorsUsed = 0;
    uint32_t colorsImportant = 0;
};
#pragma pack(pop)

bool writeOpened(FILE* file, const std::vector<uint8_t>& bgra, uint32_t width, uint32_t height) {
    const size_t expected = static_cast<size_t>(width) * height * 4;

    BmpFileHeader fileHeader;
    BmpInfoHeader infoHeader;
    fileHeader.offset = sizeof(BmpFileHeader) + sizeof(BmpInfoHeader);
    fileHeader.size = fileHeader.offset + static_cast<uint32_t>(expected);
    infoHeader.width = static_cast<int32_t>(width);
    infoHeader.height = static_cast<int32_t>(height);
    infoHeader.imageSize = static_cast<uint32_t>(expected);

    std::fwrite(&fileHeader, sizeof(fileHeader), 1, file);
    std::fwrite(&infoHeader, sizeof(infoHeader), 1, file);

    // BMP rows run bottom-up; the captured image is top-down. Alpha is forced
    // opaque because the swapchain may leave it undefined.
    std::vector<uint8_t> row(static_cast<size_t>(width) * 4);
    for (uint32_t y = 0; y < height; ++y) {
        const uint8_t* source = bgra.data() + static_cast<size_t>(height - 1 - y) * width * 4;
        std::memcpy(row.data(), source, row.size());
        for (size_t i = 3; i < row.size(); i += 4) {
            row[i] = 255;
        }
        std::fwrite(row.data(), 1, row.size(), file);
    }

    const bool ok = std::ferror(file) == 0;
    std::fclose(file);
    return ok;
}

bool argumentsValid(const std::vector<uint8_t>& bgra, uint32_t width, uint32_t height) {
    const size_t expected = static_cast<size_t>(width) * height * 4;
    return width != 0 && height != 0 && bgra.size() >= expected;
}

}  // namespace

bool writeBmp(const std::string& path, const std::vector<uint8_t>& bgra, uint32_t width,
              uint32_t height) {
    if (!argumentsValid(bgra, width, height)) {
        return false;
    }
    FILE* file = nullptr;
    if (fopen_s(&file, path.c_str(), "wb") != 0 || file == nullptr) {
        return false;
    }
    return writeOpened(file, bgra, width, height);
}

bool writeBmp(const std::wstring& path, const std::vector<uint8_t>& bgra, uint32_t width,
              uint32_t height) {
    if (!argumentsValid(bgra, width, height)) {
        return false;
    }
    FILE* file = nullptr;
    if (_wfopen_s(&file, path.c_str(), L"wb") != 0 || file == nullptr) {
        return false;
    }
    return writeOpened(file, bgra, width, height);
}

}  // namespace mex
