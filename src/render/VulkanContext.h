#pragma once

#include <windows.h>
#include <vulkan/vulkan.h>

#include <cstdint>
#include <functional>
#include <stdexcept>
#include <string>

namespace mex {

// Thrown for any unrecoverable Vulkan failure. Application::run turns it into a
// message box rather than letting it escape wWinMain.
class VulkanError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

const char* vkResultName(VkResult result);
void vkCheck(VkResult result, const char* what);

struct GpuInfo {
    std::string name = "<unknown>";
    VkPhysicalDeviceType type = VK_PHYSICAL_DEVICE_TYPE_OTHER;
    uint32_t apiVersion = 0;

    // Perturbation deltas want FP64. Milestone 1 only probes and reports it —
    // see design review §10 P1: absence is a capability note, not a hard stop.
    bool shaderFloat64 = false;
};

// Owns the instance, surface, physical/logical device and the single queue used
// for graphics, compute and present.
class VulkanContext {
public:
    VulkanContext() = default;
    ~VulkanContext();

    VulkanContext(const VulkanContext&) = delete;
    VulkanContext& operator=(const VulkanContext&) = delete;

    void init(HWND hwnd);
    void destroy();

    VkInstance instance() const { return instance_; }
    VkSurfaceKHR surface() const { return surface_; }
    VkPhysicalDevice physicalDevice() const { return physicalDevice_; }
    VkDevice device() const { return device_; }
    VkQueue queue() const { return queue_; }
    uint32_t queueFamily() const { return queueFamily_; }
    const GpuInfo& gpu() const { return gpu_; }

    uint32_t findMemoryType(uint32_t typeBits, VkMemoryPropertyFlags properties) const;

    // Records and runs a command buffer synchronously. Used for the one-off
    // uploads and layout transitions that happen outside the frame loop.
    void submitImmediate(const std::function<void(VkCommandBuffer)>& record);

    VkShaderModule createShaderModule(const uint32_t* code, size_t byteCount) const;

private:
    void createInstance();
    void createDebugMessenger();
    void createSurface(HWND hwnd);
    void pickPhysicalDevice();
    void createDevice();
    void createTransientPool();

    VkInstance instance_ = VK_NULL_HANDLE;
    VkDebugUtilsMessengerEXT debugMessenger_ = VK_NULL_HANDLE;
    VkSurfaceKHR surface_ = VK_NULL_HANDLE;
    VkPhysicalDevice physicalDevice_ = VK_NULL_HANDLE;
    VkDevice device_ = VK_NULL_HANDLE;
    VkQueue queue_ = VK_NULL_HANDLE;
    VkCommandPool transientPool_ = VK_NULL_HANDLE;
    uint32_t queueFamily_ = UINT32_MAX;
    bool validationEnabled_ = false;
    GpuInfo gpu_;
};

}  // namespace mex
