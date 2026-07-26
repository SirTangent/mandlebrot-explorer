#pragma once

#include "render/ColorPass.h"
#include "render/IterationPass.h"
#include "render/PaletteLut.h"
#include "render/Swapchain.h"
#include "render/VulkanContext.h"

#include <cstdint>
#include <vector>

namespace mex {

// The renderer's view of the scene: a plain snapshot with no BigFloat in it, so
// the render layer never depends on the maths layer (design §3). Coordinates are
// deltas from the reference orbit's centre, never absolute -- that is what keeps
// them representable in a double at deep zoom.
struct ViewParams {
    double deltaOriginX = 0.0;
    double deltaOriginY = 0.0;
    double stepX = 0.0;
    double stepY = 0.0;
    int maxIterations = 512;
    int orbitLength = 0;
};

// Owns every Vulkan object and is driven entirely from the main thread
// (design §9).
class RenderEngine {
public:
    RenderEngine() = default;
    ~RenderEngine();

    RenderEngine(const RenderEngine&) = delete;
    RenderEngine& operator=(const RenderEngine&) = delete;

    void init(HWND hwnd, uint32_t width, uint32_t height);
    void destroy();

    // Records the new drawable size; the swapchain is rebuilt lazily on the next
    // renderFrame so a burst of WM_SIZE messages costs one rebuild.
    void resize(uint32_t width, uint32_t height);

    // Marks the iteration image stale; the next frame re-dispatches compute.
    void setView(const ViewParams& params);

    // Hands the reference orbit to the GPU. Interleaved x, y per point.
    void uploadOrbit(const std::vector<double>& points);

    // Palette and colour cycling only re-run the cheap colour pass.
    void setPalette(int index);
    int palette() const { return palette_.selected(); }
    void setColorPush(const ColorPush& push);
    const ColorPush& colorPush() const { return colorPush_; }

    // Returns true when a frame was presented.
    bool renderFrame();

    // Asks for the next rendered frame to be copied back to host memory. The
    // copy is recorded into that frame's command buffer, because a presented
    // swapchain image belongs to the presentation engine and may not be
    // transitioned until it has been acquired again.
    void requestCapture() { captureRequested_ = true; }

    // Retrieves the pixels once the requested frame has been rendered. BGRA8.
    bool takeCapture(std::vector<uint8_t>& bgra, uint32_t& width, uint32_t& height);

    const GpuInfo& gpu() const { return ctx_.gpu(); }
    uint64_t framesPresented() const { return framesPresented_; }
    uint64_t computeDispatches() const { return computeDispatches_; }
    VkExtent2D extent() const { return swapchain_.extent(); }

private:
    static constexpr uint32_t kFramesInFlight = 2;

    void createRenderPass();
    void createCommandResources();
    void createSyncObjects();
    void destroySyncObjects();
    void rebuildSwapchain();
    void recordCommandBuffer(VkCommandBuffer cmd, uint32_t imageIndex);
    void recordCaptureCopy(VkCommandBuffer cmd, uint32_t imageIndex);
    void ensureCaptureBuffer(VkDeviceSize byteCount);
    void destroyCaptureBuffer();

    VulkanContext ctx_;
    Swapchain swapchain_;
    IterationPass iterationPass_;
    ColorPass colorPass_;
    PaletteLut palette_;

    VkRenderPass renderPass_ = VK_NULL_HANDLE;
    VkCommandPool commandPool_ = VK_NULL_HANDLE;
    std::vector<VkCommandBuffer> commandBuffers_;

    // imageAvailable/inFlight are per frame-in-flight; renderFinished is per
    // swapchain image, which is what the present-wait semaphore must key off to
    // stay validation-clean.
    std::vector<VkSemaphore> imageAvailable_;
    std::vector<VkSemaphore> renderFinished_;
    std::vector<VkFence> inFlight_;
    std::vector<VkFence> imagesInFlight_;

    ViewParams view_;
    ColorPush colorPush_;

    uint32_t currentFrame_ = 0;
    uint32_t pendingWidth_ = 0;
    uint32_t pendingHeight_ = 0;
    bool needsRebuild_ = false;

    // Set whenever the view changes; cleared once compute has re-run. Milestone 4
    // replaces this with the tile scheduler.
    bool computeDirty_ = true;

    uint64_t framesPresented_ = 0;
    uint64_t computeDispatches_ = 0;

    bool captureRequested_ = false;
    bool captureReady_ = false;
    VkBuffer captureBuffer_ = VK_NULL_HANDLE;
    VkDeviceMemory captureMemory_ = VK_NULL_HANDLE;
    VkDeviceSize captureCapacity_ = 0;
    VkExtent2D captureExtent_{0, 0};
};

}  // namespace mex
