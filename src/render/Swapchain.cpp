#include "render/Swapchain.h"

#include "util/Log.h"

#include <algorithm>

namespace mex {
namespace {

VkSurfaceFormatKHR chooseFormat(const std::vector<VkSurfaceFormatKHR>& formats) {
    for (const auto& format : formats) {
        if ((format.format == VK_FORMAT_B8G8R8A8_UNORM ||
             format.format == VK_FORMAT_R8G8B8A8_UNORM) &&
            format.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) {
            return format;
        }
    }
    return formats.front();
}

VkPresentModeKHR choosePresentMode(const std::vector<VkPresentModeKHR>& modes) {
    // MAILBOX keeps interaction latency low; FIFO is the guaranteed fallback.
    for (VkPresentModeKHR mode : modes) {
        if (mode == VK_PRESENT_MODE_MAILBOX_KHR) {
            return mode;
        }
    }
    return VK_PRESENT_MODE_FIFO_KHR;
}

}  // namespace

Swapchain::~Swapchain() {
    destroy();
}

bool Swapchain::create(VulkanContext& ctx, uint32_t width, uint32_t height) {
    ctx_ = &ctx;

    VkSurfaceCapabilitiesKHR caps{};
    vkCheck(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(ctx.physicalDevice(), ctx.surface(), &caps),
            "vkGetPhysicalDeviceSurfaceCapabilitiesKHR");

    VkExtent2D extent{};
    if (caps.currentExtent.width != UINT32_MAX) {
        extent = caps.currentExtent;
    } else {
        extent.width = std::clamp(width, caps.minImageExtent.width, caps.maxImageExtent.width);
        extent.height = std::clamp(height, caps.minImageExtent.height, caps.maxImageExtent.height);
    }
    if (extent.width == 0 || extent.height == 0) {
        // Minimised: a zero-extent swapchain is invalid, so stay uninitialised.
        return false;
    }

    uint32_t formatCount = 0;
    vkGetPhysicalDeviceSurfaceFormatsKHR(ctx.physicalDevice(), ctx.surface(), &formatCount, nullptr);
    std::vector<VkSurfaceFormatKHR> formats(formatCount);
    vkGetPhysicalDeviceSurfaceFormatsKHR(ctx.physicalDevice(), ctx.surface(), &formatCount,
                                         formats.data());
    if (formats.empty()) {
        throw VulkanError("Surface reports no supported formats.");
    }

    uint32_t modeCount = 0;
    vkGetPhysicalDeviceSurfacePresentModesKHR(ctx.physicalDevice(), ctx.surface(), &modeCount,
                                              nullptr);
    std::vector<VkPresentModeKHR> modes(modeCount);
    vkGetPhysicalDeviceSurfacePresentModesKHR(ctx.physicalDevice(), ctx.surface(), &modeCount,
                                              modes.data());

    const VkSurfaceFormatKHR surfaceFormat = chooseFormat(formats);
    const VkPresentModeKHR presentMode = choosePresentMode(modes);

    uint32_t imageCount = caps.minImageCount + 1;
    if (caps.maxImageCount > 0) {
        imageCount = std::min(imageCount, caps.maxImageCount);
    }

    VkSwapchainCreateInfoKHR info{};
    info.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
    info.surface = ctx.surface();
    info.minImageCount = imageCount;
    info.imageFormat = surfaceFormat.format;
    info.imageColorSpace = surfaceFormat.colorSpace;
    info.imageExtent = extent;
    info.imageArrayLayers = 1;
    info.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    info.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    info.preTransform = caps.currentTransform;
    info.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    info.presentMode = presentMode;
    info.clipped = VK_TRUE;
    info.oldSwapchain = VK_NULL_HANDLE;

    // TRANSFER_SRC backs the future PNG export path; drop it if unsupported.
    if ((caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_SRC_BIT) == 0) {
        info.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    }

    vkCheck(vkCreateSwapchainKHR(ctx.device(), &info, nullptr, &swapchain_),
            "vkCreateSwapchainKHR");

    format_ = surfaceFormat.format;
    extent_ = extent;

    uint32_t actualCount = 0;
    vkGetSwapchainImagesKHR(ctx.device(), swapchain_, &actualCount, nullptr);
    images_.resize(actualCount);
    vkGetSwapchainImagesKHR(ctx.device(), swapchain_, &actualCount, images_.data());

    views_.resize(actualCount);
    for (uint32_t i = 0; i < actualCount; ++i) {
        VkImageViewCreateInfo viewInfo{};
        viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        viewInfo.image = images_[i];
        viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
        viewInfo.format = format_;
        viewInfo.components = {VK_COMPONENT_SWIZZLE_IDENTITY, VK_COMPONENT_SWIZZLE_IDENTITY,
                               VK_COMPONENT_SWIZZLE_IDENTITY, VK_COMPONENT_SWIZZLE_IDENTITY};
        viewInfo.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        viewInfo.subresourceRange.levelCount = 1;
        viewInfo.subresourceRange.layerCount = 1;
        vkCheck(vkCreateImageView(ctx.device(), &viewInfo, nullptr, &views_[i]),
                "vkCreateImageView");
    }

    log::info("Swapchain: {}x{}, {} images, format {}, present mode {}", extent_.width,
              extent_.height, actualCount, static_cast<int>(format_),
              presentMode == VK_PRESENT_MODE_MAILBOX_KHR ? "MAILBOX" : "FIFO");
    return true;
}

void Swapchain::createFramebuffers(VkRenderPass renderPass) {
    framebuffers_.resize(views_.size());
    for (size_t i = 0; i < views_.size(); ++i) {
        VkImageView attachments[] = {views_[i]};

        VkFramebufferCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
        info.renderPass = renderPass;
        info.attachmentCount = 1;
        info.pAttachments = attachments;
        info.width = extent_.width;
        info.height = extent_.height;
        info.layers = 1;
        vkCheck(vkCreateFramebuffer(ctx_->device(), &info, nullptr, &framebuffers_[i]),
                "vkCreateFramebuffer");
    }
}

void Swapchain::destroy() {
    if (!ctx_ || !ctx_->device()) {
        return;
    }
    for (VkFramebuffer framebuffer : framebuffers_) {
        vkDestroyFramebuffer(ctx_->device(), framebuffer, nullptr);
    }
    framebuffers_.clear();

    for (VkImageView view : views_) {
        vkDestroyImageView(ctx_->device(), view, nullptr);
    }
    views_.clear();
    images_.clear();

    if (swapchain_) {
        vkDestroySwapchainKHR(ctx_->device(), swapchain_, nullptr);
        swapchain_ = VK_NULL_HANDLE;
    }
    extent_ = {0, 0};
}

}  // namespace mex
