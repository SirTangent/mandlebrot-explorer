#include "render/RenderEngine.h"

#include "util/Log.h"

#include <algorithm>

namespace mex {
namespace {

// Only visible where the fractal has not been drawn yet (first frame, or a
// resize that outran compute).
constexpr VkClearValue kClearColor{{{0.06f, 0.07f, 0.14f, 1.0f}}};

}  // namespace

RenderEngine::~RenderEngine() {
    destroy();
}

void RenderEngine::init(HWND hwnd, uint32_t width, uint32_t height) {
    pendingWidth_ = width;
    pendingHeight_ = height;

    ctx_.init(hwnd);

    if (swapchain_.create(ctx_, width, height)) {
        createRenderPass();
        swapchain_.createFramebuffers(renderPass_);
    } else {
        // Started minimised; the render pass needs a format, so defer to the
        // first successful rebuild.
        needsRebuild_ = true;
    }

    createCommandResources();
    createSyncObjects();

    iterationPass_.init(ctx_);
    palette_.init(ctx_);

    if (renderPass_ != VK_NULL_HANDLE) {
        colorPass_.init(ctx_, renderPass_);
        const VkExtent2D extent = swapchain_.extent();
        iterationPass_.resize(extent.width, extent.height);
        colorPass_.setInputs(iterationPass_.imageView(), palette_.view());
    }

    log::info("RenderEngine ready");
}

void RenderEngine::createRenderPass() {
    VkAttachmentDescription color{};
    color.format = swapchain_.format();
    color.samples = VK_SAMPLE_COUNT_1_BIT;
    color.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    color.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    color.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    color.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    color.finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;

    VkAttachmentReference colorRef{};
    colorRef.attachment = 0;
    colorRef.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

    VkSubpassDescription subpass{};
    subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.colorAttachmentCount = 1;
    subpass.pColorAttachments = &colorRef;

    VkSubpassDependency dependency{};
    dependency.srcSubpass = VK_SUBPASS_EXTERNAL;
    dependency.dstSubpass = 0;
    dependency.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    dependency.srcAccessMask = 0;
    dependency.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    dependency.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;

    VkRenderPassCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
    info.attachmentCount = 1;
    info.pAttachments = &color;
    info.subpassCount = 1;
    info.pSubpasses = &subpass;
    info.dependencyCount = 1;
    info.pDependencies = &dependency;

    vkCheck(vkCreateRenderPass(ctx_.device(), &info, nullptr, &renderPass_),
            "vkCreateRenderPass");
}

void RenderEngine::createCommandResources() {
    VkCommandPoolCreateInfo poolInfo{};
    poolInfo.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    poolInfo.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    poolInfo.queueFamilyIndex = ctx_.queueFamily();
    vkCheck(vkCreateCommandPool(ctx_.device(), &poolInfo, nullptr, &commandPool_),
            "vkCreateCommandPool");

    commandBuffers_.resize(kFramesInFlight);
    VkCommandBufferAllocateInfo allocInfo{};
    allocInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    allocInfo.commandPool = commandPool_;
    allocInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    allocInfo.commandBufferCount = kFramesInFlight;
    vkCheck(vkAllocateCommandBuffers(ctx_.device(), &allocInfo, commandBuffers_.data()),
            "vkAllocateCommandBuffers");
}

void RenderEngine::createSyncObjects() {
    VkSemaphoreCreateInfo semaphoreInfo{};
    semaphoreInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;

    VkFenceCreateInfo fenceInfo{};
    fenceInfo.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
    fenceInfo.flags = VK_FENCE_CREATE_SIGNALED_BIT;

    imageAvailable_.resize(kFramesInFlight);
    inFlight_.resize(kFramesInFlight);
    for (uint32_t i = 0; i < kFramesInFlight; ++i) {
        vkCheck(vkCreateSemaphore(ctx_.device(), &semaphoreInfo, nullptr, &imageAvailable_[i]),
                "vkCreateSemaphore(imageAvailable)");
        vkCheck(vkCreateFence(ctx_.device(), &fenceInfo, nullptr, &inFlight_[i]),
                "vkCreateFence(inFlight)");
    }

    const uint32_t images = swapchain_.valid() ? swapchain_.imageCount() : 0;
    renderFinished_.resize(images);
    for (uint32_t i = 0; i < images; ++i) {
        vkCheck(vkCreateSemaphore(ctx_.device(), &semaphoreInfo, nullptr, &renderFinished_[i]),
                "vkCreateSemaphore(renderFinished)");
    }
    imagesInFlight_.assign(images, VK_NULL_HANDLE);
}

void RenderEngine::destroySyncObjects() {
    for (VkSemaphore semaphore : imageAvailable_) {
        vkDestroySemaphore(ctx_.device(), semaphore, nullptr);
    }
    imageAvailable_.clear();

    for (VkSemaphore semaphore : renderFinished_) {
        vkDestroySemaphore(ctx_.device(), semaphore, nullptr);
    }
    renderFinished_.clear();

    for (VkFence fence : inFlight_) {
        vkDestroyFence(ctx_.device(), fence, nullptr);
    }
    inFlight_.clear();
    imagesInFlight_.clear();
}

void RenderEngine::resize(uint32_t width, uint32_t height) {
    pendingWidth_ = width;
    pendingHeight_ = height;
    needsRebuild_ = true;
}

void RenderEngine::setView(const ViewParams& params) {
    view_ = params;
    computeDirty_ = true;
}

void RenderEngine::uploadOrbit(const std::vector<double>& points) {
    iterationPass_.uploadOrbit(points.data(), points.size());
    computeDirty_ = true;
}

void RenderEngine::setPalette(int index) {
    vkDeviceWaitIdle(ctx_.device());
    palette_.select(index);
}

void RenderEngine::setColorPush(const ColorPush& push) {
    colorPush_ = push;
}

void RenderEngine::rebuildSwapchain() {
    vkDeviceWaitIdle(ctx_.device());

    const uint32_t previousImages = swapchain_.valid() ? swapchain_.imageCount() : 0;
    swapchain_.destroy();

    if (!swapchain_.create(ctx_, pendingWidth_, pendingHeight_)) {
        // Still minimised. Stay in the rebuild state and skip rendering.
        return;
    }

    const bool firstRenderPass = renderPass_ == VK_NULL_HANDLE;
    if (firstRenderPass) {
        createRenderPass();
    }
    swapchain_.createFramebuffers(renderPass_);
    if (firstRenderPass) {
        colorPass_.init(ctx_, renderPass_);
    }

    // The per-image semaphore array has to track the image count, which can
    // change when the surface is recreated.
    if (swapchain_.imageCount() != previousImages) {
        for (VkSemaphore semaphore : renderFinished_) {
            vkDestroySemaphore(ctx_.device(), semaphore, nullptr);
        }
        renderFinished_.assign(swapchain_.imageCount(), VK_NULL_HANDLE);

        VkSemaphoreCreateInfo semaphoreInfo{};
        semaphoreInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
        for (uint32_t i = 0; i < swapchain_.imageCount(); ++i) {
            vkCheck(vkCreateSemaphore(ctx_.device(), &semaphoreInfo, nullptr, &renderFinished_[i]),
                    "vkCreateSemaphore(renderFinished)");
        }
    }
    imagesInFlight_.assign(swapchain_.imageCount(), VK_NULL_HANDLE);

    const VkExtent2D extent = swapchain_.extent();
    iterationPass_.resize(extent.width, extent.height);
    colorPass_.setInputs(iterationPass_.imageView(), palette_.view());

    computeDirty_ = true;
    needsRebuild_ = false;
}

void RenderEngine::recordCommandBuffer(VkCommandBuffer cmd, uint32_t imageIndex) {
    VkCommandBufferBeginInfo beginInfo{};
    beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkCheck(vkBeginCommandBuffer(cmd, &beginInfo), "vkBeginCommandBuffer");

    const VkExtent2D extent = swapchain_.extent();

    if (computeDirty_ && iterationPass_.hasImage() && view_.orbitLength >= 2) {
        IterationPush push{};
        push.deltaOriginX = view_.deltaOriginX;
        push.deltaOriginY = view_.deltaOriginY;
        push.stepX = view_.stepX;
        push.stepY = view_.stepY;
        push.width = static_cast<int32_t>(extent.width);
        push.height = static_cast<int32_t>(extent.height);
        push.maxIterations = view_.maxIterations;
        push.orbitLength = view_.orbitLength;
        iterationPass_.dispatch(cmd, push);
        ++computeDispatches_;
    }

    VkRenderPassBeginInfo passInfo{};
    passInfo.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
    passInfo.renderPass = renderPass_;
    passInfo.framebuffer = swapchain_.framebuffer(imageIndex);
    passInfo.renderArea.offset = {0, 0};
    passInfo.renderArea.extent = extent;
    passInfo.clearValueCount = 1;
    passInfo.pClearValues = &kClearColor;

    vkCmdBeginRenderPass(cmd, &passInfo, VK_SUBPASS_CONTENTS_INLINE);

    VkViewport viewport{};
    viewport.width = static_cast<float>(extent.width);
    viewport.height = static_cast<float>(extent.height);
    viewport.maxDepth = 1.0f;
    vkCmdSetViewport(cmd, 0, 1, &viewport);

    VkRect2D scissor{};
    scissor.extent = extent;
    vkCmdSetScissor(cmd, 0, 1, &scissor);

    colorPass_.record(cmd, colorPush_);

    vkCmdEndRenderPass(cmd);

    if (captureRequested_) {
        recordCaptureCopy(cmd, imageIndex);
    }

    vkCheck(vkEndCommandBuffer(cmd), "vkEndCommandBuffer");
}

bool RenderEngine::renderFrame() {
    if (needsRebuild_) {
        rebuildSwapchain();
    }
    if (!swapchain_.valid()) {
        return false;
    }

    vkCheck(vkWaitForFences(ctx_.device(), 1, &inFlight_[currentFrame_], VK_TRUE, UINT64_MAX),
            "vkWaitForFences");

    uint32_t imageIndex = 0;
    const VkResult acquire =
        vkAcquireNextImageKHR(ctx_.device(), swapchain_.handle(), UINT64_MAX,
                              imageAvailable_[currentFrame_], VK_NULL_HANDLE, &imageIndex);
    if (acquire == VK_ERROR_OUT_OF_DATE_KHR) {
        needsRebuild_ = true;
        return false;
    }
    if (acquire != VK_SUCCESS && acquire != VK_SUBOPTIMAL_KHR) {
        vkCheck(acquire, "vkAcquireNextImageKHR");
    }

    // Do not reuse an image whose previous submission is still executing.
    if (imagesInFlight_[imageIndex] != VK_NULL_HANDLE) {
        vkCheck(vkWaitForFences(ctx_.device(), 1, &imagesInFlight_[imageIndex], VK_TRUE,
                                UINT64_MAX),
                "vkWaitForFences(image)");
    }
    imagesInFlight_[imageIndex] = inFlight_[currentFrame_];

    vkCheck(vkResetFences(ctx_.device(), 1, &inFlight_[currentFrame_]), "vkResetFences");

    VkCommandBuffer cmd = commandBuffers_[currentFrame_];
    vkCheck(vkResetCommandBuffer(cmd, 0), "vkResetCommandBuffer");
    recordCommandBuffer(cmd, imageIndex);
    computeDirty_ = false;

    const VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;

    VkSubmitInfo submit{};
    submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    submit.waitSemaphoreCount = 1;
    submit.pWaitSemaphores = &imageAvailable_[currentFrame_];
    submit.pWaitDstStageMask = &waitStage;
    submit.commandBufferCount = 1;
    submit.pCommandBuffers = &cmd;
    submit.signalSemaphoreCount = 1;
    submit.pSignalSemaphores = &renderFinished_[imageIndex];

    vkCheck(vkQueueSubmit(ctx_.queue(), 1, &submit, inFlight_[currentFrame_]), "vkQueueSubmit");

    VkSwapchainKHR swapchainHandle = swapchain_.handle();
    VkPresentInfoKHR present{};
    present.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
    present.waitSemaphoreCount = 1;
    present.pWaitSemaphores = &renderFinished_[imageIndex];
    present.swapchainCount = 1;
    present.pSwapchains = &swapchainHandle;
    present.pImageIndices = &imageIndex;

    const VkResult presented = vkQueuePresentKHR(ctx_.queue(), &present);
    if (presented == VK_ERROR_OUT_OF_DATE_KHR || presented == VK_SUBOPTIMAL_KHR) {
        needsRebuild_ = true;
    } else if (presented != VK_SUCCESS) {
        vkCheck(presented, "vkQueuePresentKHR");
    }

    if (captureRequested_) {
        // The copy lives in the command buffer just submitted, so wait for it
        // before the pixels can be read.
        vkCheck(vkWaitForFences(ctx_.device(), 1, &inFlight_[currentFrame_], VK_TRUE, UINT64_MAX),
                "vkWaitForFences(capture)");
        captureRequested_ = false;
        captureReady_ = true;
    }

    currentFrame_ = (currentFrame_ + 1) % kFramesInFlight;
    ++framesPresented_;
    return true;
}

void RenderEngine::ensureCaptureBuffer(VkDeviceSize byteCount) {
    if (captureCapacity_ >= byteCount && captureBuffer_ != VK_NULL_HANDLE) {
        return;
    }
    destroyCaptureBuffer();

    VkBufferCreateInfo bufferInfo{};
    bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    bufferInfo.size = byteCount;
    bufferInfo.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    vkCheck(vkCreateBuffer(ctx_.device(), &bufferInfo, nullptr, &captureBuffer_),
            "vkCreateBuffer(capture)");

    VkMemoryRequirements requirements{};
    vkGetBufferMemoryRequirements(ctx_.device(), captureBuffer_, &requirements);

    VkMemoryAllocateInfo allocInfo{};
    allocInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    allocInfo.allocationSize = requirements.size;
    allocInfo.memoryTypeIndex = ctx_.findMemoryType(requirements.memoryTypeBits,
                                                    VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                                        VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    vkCheck(vkAllocateMemory(ctx_.device(), &allocInfo, nullptr, &captureMemory_),
            "vkAllocateMemory(capture)");
    vkCheck(vkBindBufferMemory(ctx_.device(), captureBuffer_, captureMemory_, 0),
            "vkBindBufferMemory(capture)");
    captureCapacity_ = byteCount;
}

void RenderEngine::destroyCaptureBuffer() {
    if (captureBuffer_) {
        vkDestroyBuffer(ctx_.device(), captureBuffer_, nullptr);
        captureBuffer_ = VK_NULL_HANDLE;
    }
    if (captureMemory_) {
        vkFreeMemory(ctx_.device(), captureMemory_, nullptr);
        captureMemory_ = VK_NULL_HANDLE;
    }
    captureCapacity_ = 0;
}

void RenderEngine::recordCaptureCopy(VkCommandBuffer cmd, uint32_t imageIndex) {
    const VkExtent2D extent = swapchain_.extent();
    const VkDeviceSize byteCount = static_cast<VkDeviceSize>(extent.width) * extent.height * 4;
    ensureCaptureBuffer(byteCount);
    captureExtent_ = extent;

    VkImage source = swapchain_.image(imageIndex);

    // The render pass left the image in PRESENT_SRC_KHR. We still hold it (this
    // runs before vkQueuePresentKHR), so transitioning it here is legal.
    VkImageMemoryBarrier barrier{};
    barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    barrier.oldLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = source;
    barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    barrier.subresourceRange.levelCount = 1;
    barrier.subresourceRange.layerCount = 1;
    barrier.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    barrier.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                         VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &barrier);

    VkBufferImageCopy region{};
    region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    region.imageSubresource.layerCount = 1;
    region.imageExtent = {extent.width, extent.height, 1};
    vkCmdCopyImageToBuffer(cmd, source, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, captureBuffer_, 1,
                           &region);

    // Restore the layout the presentation engine expects.
    barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    barrier.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    barrier.srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    barrier.dstAccessMask = 0;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT,
                         VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0, 0, nullptr, 0, nullptr, 1,
                         &barrier);
}

bool RenderEngine::takeCapture(std::vector<uint8_t>& bgra, uint32_t& width, uint32_t& height) {
    if (!captureReady_ || captureBuffer_ == VK_NULL_HANDLE) {
        return false;
    }
    width = captureExtent_.width;
    height = captureExtent_.height;
    const VkDeviceSize byteCount = static_cast<VkDeviceSize>(width) * height * 4;

    void* mapped = nullptr;
    vkCheck(vkMapMemory(ctx_.device(), captureMemory_, 0, byteCount, 0, &mapped),
            "vkMapMemory(capture)");
    bgra.assign(static_cast<const uint8_t*>(mapped),
                static_cast<const uint8_t*>(mapped) + byteCount);
    vkUnmapMemory(ctx_.device(), captureMemory_);

    // The chosen surface format is one of the BGRA/RGBA UNORM pair; swap when it
    // is the RGBA one so callers always receive BGRA.
    if (swapchain_.format() == VK_FORMAT_R8G8B8A8_UNORM) {
        for (size_t i = 0; i + 3 < bgra.size(); i += 4) {
            std::swap(bgra[i], bgra[i + 2]);
        }
    }
    captureReady_ = false;
    return true;
}

void RenderEngine::destroy() {
    if (!ctx_.device()) {
        return;
    }
    vkDeviceWaitIdle(ctx_.device());

    destroyCaptureBuffer();
    colorPass_.destroy();
    palette_.destroy();
    iterationPass_.destroy();

    destroySyncObjects();

    if (commandPool_) {
        vkDestroyCommandPool(ctx_.device(), commandPool_, nullptr);
        commandPool_ = VK_NULL_HANDLE;
        commandBuffers_.clear();
    }

    swapchain_.destroy();

    if (renderPass_) {
        vkDestroyRenderPass(ctx_.device(), renderPass_, nullptr);
        renderPass_ = VK_NULL_HANDLE;
    }

    ctx_.destroy();
}

}  // namespace mex
