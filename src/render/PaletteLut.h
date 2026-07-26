#pragma once

#include "render/VulkanContext.h"

namespace mex {

// A 1D RGBA8 lookup table sampled by the colour pass. Swapping palettes only
// re-uploads this texture -- no re-iteration (design §2).
class PaletteLut {
public:
    static constexpr uint32_t kResolution = 256;

    PaletteLut() = default;
    ~PaletteLut();

    PaletteLut(const PaletteLut&) = delete;
    PaletteLut& operator=(const PaletteLut&) = delete;

    void init(VulkanContext& ctx);
    void destroy();

    void select(int index);
    int selected() const { return selected_; }

    static int count();
    static const char* name(int index);

    VkImageView view() const { return view_; }

private:
    void upload(const uint8_t* texels);

    VulkanContext* ctx_ = nullptr;
    VkImage image_ = VK_NULL_HANDLE;
    VkDeviceMemory memory_ = VK_NULL_HANDLE;
    VkImageView view_ = VK_NULL_HANDLE;
    int selected_ = 0;
};

}  // namespace mex
