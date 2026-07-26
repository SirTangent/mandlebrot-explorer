#include "render/PaletteLut.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <vector>

namespace mex {
namespace {

struct ColorStop {
    float position;
    uint8_t r;
    uint8_t g;
    uint8_t b;
};

struct Palette {
    const char* name;
    std::vector<ColorStop> stops;
};

// The first entry is the classic Ultra Fractal gradient; the rest give the
// milestone 3 palette combobox something to choose from.
const std::vector<Palette>& palettes() {
    static const std::vector<Palette> kPalettes = {
        {"Ultra Fractal",
         {{0.0f, 0, 7, 100},
          {0.16f, 32, 107, 203},
          {0.42f, 237, 255, 255},
          {0.6425f, 255, 170, 0},
          {0.8575f, 0, 2, 0},
          {1.0f, 0, 7, 100}}},
        {"Ember",
         {{0.0f, 0, 0, 0},
          {0.25f, 120, 20, 0},
          {0.5f, 255, 120, 0},
          {0.75f, 255, 230, 150},
          {1.0f, 0, 0, 0}}},
        {"Ocean",
         {{0.0f, 4, 12, 40},
          {0.3f, 0, 90, 140},
          {0.55f, 60, 200, 210},
          {0.8f, 235, 250, 250},
          {1.0f, 4, 12, 40}}},
        {"Monochrome",
         {{0.0f, 0, 0, 0}, {0.5f, 255, 255, 255}, {1.0f, 0, 0, 0}}},
    };
    return kPalettes;
}

uint8_t mix(uint8_t a, uint8_t b, float t) {
    const float value = static_cast<float>(a) + (static_cast<float>(b) - static_cast<float>(a)) * t;
    return static_cast<uint8_t>(std::clamp(value + 0.5f, 0.0f, 255.0f));
}

void buildTexels(const Palette& palette, uint8_t* out) {
    for (uint32_t i = 0; i < PaletteLut::kResolution; ++i) {
        const float position = static_cast<float>(i) / static_cast<float>(PaletteLut::kResolution);

        size_t segment = 0;
        while (segment + 2 < palette.stops.size() && palette.stops[segment + 1].position < position) {
            ++segment;
        }
        const ColorStop& from = palette.stops[segment];
        const ColorStop& to = palette.stops[segment + 1];
        const float span = std::max(to.position - from.position, 1e-6f);
        const float t = std::clamp((position - from.position) / span, 0.0f, 1.0f);

        out[i * 4 + 0] = mix(from.r, to.r, t);
        out[i * 4 + 1] = mix(from.g, to.g, t);
        out[i * 4 + 2] = mix(from.b, to.b, t);
        out[i * 4 + 3] = 255;
    }
}

}  // namespace

PaletteLut::~PaletteLut() {
    destroy();
}

int PaletteLut::count() {
    return static_cast<int>(palettes().size());
}

const char* PaletteLut::name(int index) {
    const auto& list = palettes();
    if (index < 0 || index >= static_cast<int>(list.size())) {
        return "";
    }
    return list[static_cast<size_t>(index)].name;
}

void PaletteLut::init(VulkanContext& ctx) {
    ctx_ = &ctx;

    VkImageCreateInfo imageInfo{};
    imageInfo.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    imageInfo.imageType = VK_IMAGE_TYPE_1D;
    imageInfo.format = VK_FORMAT_R8G8B8A8_UNORM;
    imageInfo.extent = {kResolution, 1, 1};
    imageInfo.mipLevels = 1;
    imageInfo.arrayLayers = 1;
    imageInfo.samples = VK_SAMPLE_COUNT_1_BIT;
    imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
    imageInfo.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    imageInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    vkCheck(vkCreateImage(ctx_->device(), &imageInfo, nullptr, &image_), "vkCreateImage(palette)");

    VkMemoryRequirements requirements{};
    vkGetImageMemoryRequirements(ctx_->device(), image_, &requirements);

    VkMemoryAllocateInfo allocInfo{};
    allocInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    allocInfo.allocationSize = requirements.size;
    allocInfo.memoryTypeIndex =
        ctx_->findMemoryType(requirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    vkCheck(vkAllocateMemory(ctx_->device(), &allocInfo, nullptr, &memory_),
            "vkAllocateMemory(palette)");
    vkCheck(vkBindImageMemory(ctx_->device(), image_, memory_, 0), "vkBindImageMemory(palette)");

    VkImageViewCreateInfo viewInfo{};
    viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    viewInfo.image = image_;
    viewInfo.viewType = VK_IMAGE_VIEW_TYPE_1D;
    viewInfo.format = VK_FORMAT_R8G8B8A8_UNORM;
    viewInfo.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    viewInfo.subresourceRange.levelCount = 1;
    viewInfo.subresourceRange.layerCount = 1;
    vkCheck(vkCreateImageView(ctx_->device(), &viewInfo, nullptr, &view_),
            "vkCreateImageView(palette)");

    select(0);
}

void PaletteLut::select(int index) {
    const auto& list = palettes();
    if (list.empty()) {
        return;
    }
    selected_ = std::clamp(index, 0, static_cast<int>(list.size()) - 1);

    std::array<uint8_t, kResolution * 4> texels{};
    buildTexels(list[static_cast<size_t>(selected_)], texels.data());
    upload(texels.data());
}

void PaletteLut::upload(const uint8_t* texels) {
    const VkDeviceSize byteCount = kResolution * 4;

    VkBufferCreateInfo bufferInfo{};
    bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    bufferInfo.size = byteCount;
    bufferInfo.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
    bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

    VkBuffer staging = VK_NULL_HANDLE;
    vkCheck(vkCreateBuffer(ctx_->device(), &bufferInfo, nullptr, &staging),
            "vkCreateBuffer(palette staging)");

    VkMemoryRequirements requirements{};
    vkGetBufferMemoryRequirements(ctx_->device(), staging, &requirements);

    VkMemoryAllocateInfo allocInfo{};
    allocInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    allocInfo.allocationSize = requirements.size;
    allocInfo.memoryTypeIndex = ctx_->findMemoryType(requirements.memoryTypeBits,
                                                     VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                                         VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);

    VkDeviceMemory stagingMemory = VK_NULL_HANDLE;
    vkCheck(vkAllocateMemory(ctx_->device(), &allocInfo, nullptr, &stagingMemory),
            "vkAllocateMemory(palette staging)");
    vkCheck(vkBindBufferMemory(ctx_->device(), staging, stagingMemory, 0),
            "vkBindBufferMemory(palette staging)");

    void* mapped = nullptr;
    vkCheck(vkMapMemory(ctx_->device(), stagingMemory, 0, byteCount, 0, &mapped),
            "vkMapMemory(palette staging)");
    std::memcpy(mapped, texels, static_cast<size_t>(byteCount));
    vkUnmapMemory(ctx_->device(), stagingMemory);

    ctx_->submitImmediate([&](VkCommandBuffer cmd) {
        VkImageMemoryBarrier barrier{};
        barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
        barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.image = image_;
        barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        barrier.subresourceRange.levelCount = 1;
        barrier.subresourceRange.layerCount = 1;
        barrier.srcAccessMask = 0;
        barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                             VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1,
                             &barrier);

        VkBufferImageCopy region{};
        region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        region.imageSubresource.layerCount = 1;
        region.imageExtent = {kResolution, 1, 1};
        vkCmdCopyBufferToImage(cmd, staging, image_, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1,
                               &region);

        barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT,
                             VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 1,
                             &barrier);
    });

    vkDestroyBuffer(ctx_->device(), staging, nullptr);
    vkFreeMemory(ctx_->device(), stagingMemory, nullptr);
}

void PaletteLut::destroy() {
    if (!ctx_ || !ctx_->device()) {
        return;
    }
    if (view_) {
        vkDestroyImageView(ctx_->device(), view_, nullptr);
        view_ = VK_NULL_HANDLE;
    }
    if (image_) {
        vkDestroyImage(ctx_->device(), image_, nullptr);
        image_ = VK_NULL_HANDLE;
    }
    if (memory_) {
        vkFreeMemory(ctx_->device(), memory_, nullptr);
        memory_ = VK_NULL_HANDLE;
    }
    ctx_ = nullptr;
}

}  // namespace mex
