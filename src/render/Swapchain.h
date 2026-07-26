#pragma once

#include "render/VulkanContext.h"

#include <vector>

namespace mex {

// Swapchain plus the per-image views and framebuffers. Recreated wholesale on
// resize; callers must vkDeviceWaitIdle before destroy().
class Swapchain {
public:
    Swapchain() = default;
    ~Swapchain();

    Swapchain(const Swapchain&) = delete;
    Swapchain& operator=(const Swapchain&) = delete;

    // Returns false when the drawable area is empty (minimised window), in which
    // case nothing is created and the caller should skip rendering.
    bool create(VulkanContext& ctx, uint32_t width, uint32_t height);
    void createFramebuffers(VkRenderPass renderPass);
    void destroy();

    bool valid() const { return swapchain_ != VK_NULL_HANDLE; }
    VkSwapchainKHR handle() const { return swapchain_; }
    VkFormat format() const { return format_; }
    VkExtent2D extent() const { return extent_; }
    uint32_t imageCount() const { return static_cast<uint32_t>(images_.size()); }
    VkFramebuffer framebuffer(uint32_t index) const { return framebuffers_[index]; }
    VkImage image(uint32_t index) const { return images_[index]; }

private:
    VulkanContext* ctx_ = nullptr;
    VkSwapchainKHR swapchain_ = VK_NULL_HANDLE;
    VkFormat format_ = VK_FORMAT_UNDEFINED;
    VkExtent2D extent_{0, 0};
    std::vector<VkImage> images_;
    std::vector<VkImageView> views_;
    std::vector<VkFramebuffer> framebuffers_;
};

}  // namespace mex
