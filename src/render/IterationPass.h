#pragma once

#include "render/VulkanContext.h"

namespace mex {

// Push constants for the iteration compute shader. Layout must match the
// `Push` block in shaders/mandelbrot.comp.
struct IterationPush {
    double originX = 0.0;
    double originY = 0.0;
    double stepX = 0.0;
    double stepY = 0.0;
    int32_t width = 0;
    int32_t height = 0;
    int32_t maxIterations = 0;
    int32_t padding = 0;
};
static_assert(sizeof(IterationPush) == 48, "IterationPush must match the shader push block");

// The compute pass: writes a smooth iteration count per pixel into an R32_SFLOAT
// storage image. Negative values mark interior points.
class IterationPass {
public:
    IterationPass() = default;
    ~IterationPass();

    IterationPass(const IterationPass&) = delete;
    IterationPass& operator=(const IterationPass&) = delete;

    void init(VulkanContext& ctx);
    void destroy();

    // Recreates the storage image. Caller must have idled the device.
    void resize(uint32_t width, uint32_t height);

    // Transitions to GENERAL, dispatches, then transitions to
    // SHADER_READ_ONLY_OPTIMAL ready for the colour pass.
    void dispatch(VkCommandBuffer cmd, const IterationPush& push);

    VkImageView imageView() const { return imageView_; }
    VkExtent2D extent() const { return extent_; }
    bool hasImage() const { return image_ != VK_NULL_HANDLE; }

private:
    void createPipeline();
    void destroyImage();
    void updateDescriptor();

    VulkanContext* ctx_ = nullptr;

    VkDescriptorSetLayout descriptorLayout_ = VK_NULL_HANDLE;
    VkDescriptorPool descriptorPool_ = VK_NULL_HANDLE;
    VkDescriptorSet descriptorSet_ = VK_NULL_HANDLE;
    VkPipelineLayout pipelineLayout_ = VK_NULL_HANDLE;
    VkPipeline pipeline_ = VK_NULL_HANDLE;

    VkImage image_ = VK_NULL_HANDLE;
    VkDeviceMemory memory_ = VK_NULL_HANDLE;
    VkImageView imageView_ = VK_NULL_HANDLE;
    VkExtent2D extent_{0, 0};

    // Tracked across frames so the barrier uses the right old layout.
    VkImageLayout layout_ = VK_IMAGE_LAYOUT_UNDEFINED;
};

}  // namespace mex
