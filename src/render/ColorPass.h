#pragma once

#include "render/VulkanContext.h"

namespace mex {

// Push constants for the colourise fragment shader; must match the `Push` block
// in shaders/colorize.frag.
struct ColorPush {
    float iterationsPerCycle = 64.0f;
    float paletteOffset = 0.0f;
};

// Fullscreen pass turning the iteration image into pixels through the palette.
class ColorPass {
public:
    ColorPass() = default;
    ~ColorPass();

    ColorPass(const ColorPass&) = delete;
    ColorPass& operator=(const ColorPass&) = delete;

    void init(VulkanContext& ctx, VkRenderPass renderPass);
    void destroy();

    // Points the pass at the current iteration image and palette. Caller must
    // have idled the device if the descriptor set is already in use.
    void setInputs(VkImageView iterationView, VkImageView paletteView);

    void record(VkCommandBuffer cmd, const ColorPush& push);

    bool ready() const { return inputsBound_; }

private:
    void createPipeline(VkRenderPass renderPass);

    VulkanContext* ctx_ = nullptr;

    VkSampler iterationSampler_ = VK_NULL_HANDLE;
    VkSampler paletteSampler_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout descriptorLayout_ = VK_NULL_HANDLE;
    VkDescriptorPool descriptorPool_ = VK_NULL_HANDLE;
    VkDescriptorSet descriptorSet_ = VK_NULL_HANDLE;
    VkPipelineLayout pipelineLayout_ = VK_NULL_HANDLE;
    VkPipeline pipeline_ = VK_NULL_HANDLE;
    bool inputsBound_ = false;
};

}  // namespace mex
