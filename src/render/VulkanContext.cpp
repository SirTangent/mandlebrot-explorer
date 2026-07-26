#include "render/VulkanContext.h"

#include "util/Log.h"

#include <algorithm>
#include <vector>

namespace mex {
namespace {

constexpr const char* kValidationLayer = "VK_LAYER_KHRONOS_validation";

#if defined(MEX_ENABLE_VALIDATION)
constexpr bool kWantValidation = true;
#else
constexpr bool kWantValidation = false;
#endif

VKAPI_ATTR VkBool32 VKAPI_CALL debugCallback(
    VkDebugUtilsMessageSeverityFlagBitsEXT severity,
    VkDebugUtilsMessageTypeFlagsEXT /*types*/,
    const VkDebugUtilsMessengerCallbackDataEXT* data,
    void* /*userData*/) {
    const char* message = (data && data->pMessage) ? data->pMessage : "<no message>";

    if (severity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT) {
        log::noteValidationError();
        log::error("validation: {}", message);
    } else if (severity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT) {
        log::warn("validation: {}", message);
    } else {
        log::info("validation: {}", message);
    }
    return VK_FALSE;
}

VkDebugUtilsMessengerCreateInfoEXT debugMessengerInfo() {
    VkDebugUtilsMessengerCreateInfoEXT info{};
    info.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT;
    info.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT |
                           VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
    info.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT |
                       VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT |
                       VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
    info.pfnUserCallback = debugCallback;
    return info;
}

bool validationLayerAvailable() {
    uint32_t count = 0;
    vkEnumerateInstanceLayerProperties(&count, nullptr);
    std::vector<VkLayerProperties> layers(count);
    vkEnumerateInstanceLayerProperties(&count, layers.data());
    for (const auto& layer : layers) {
        if (std::string_view(layer.layerName) == kValidationLayer) {
            return true;
        }
    }
    return false;
}

bool deviceHasExtension(VkPhysicalDevice device, const char* name) {
    uint32_t count = 0;
    vkEnumerateDeviceExtensionProperties(device, nullptr, &count, nullptr);
    std::vector<VkExtensionProperties> extensions(count);
    vkEnumerateDeviceExtensionProperties(device, nullptr, &count, extensions.data());
    for (const auto& extension : extensions) {
        if (std::string_view(extension.extensionName) == name) {
            return true;
        }
    }
    return false;
}

// A queue family that can do graphics, compute and present keeps the whole
// engine on one queue (design §9: all Vulkan work is main-thread).
uint32_t findQueueFamily(VkPhysicalDevice device, VkSurfaceKHR surface) {
    uint32_t count = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(device, &count, nullptr);
    std::vector<VkQueueFamilyProperties> families(count);
    vkGetPhysicalDeviceQueueFamilyProperties(device, &count, families.data());

    for (uint32_t i = 0; i < count; ++i) {
        const bool graphics = (families[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) != 0;
        const bool compute = (families[i].queueFlags & VK_QUEUE_COMPUTE_BIT) != 0;
        if (!graphics || !compute) {
            continue;
        }
        VkBool32 present = VK_FALSE;
        vkGetPhysicalDeviceSurfaceSupportKHR(device, i, surface, &present);
        if (present) {
            return i;
        }
    }
    return UINT32_MAX;
}

const char* deviceTypeName(VkPhysicalDeviceType type) {
    switch (type) {
        case VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU:   return "discrete";
        case VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU: return "integrated";
        case VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU:    return "virtual";
        case VK_PHYSICAL_DEVICE_TYPE_CPU:            return "cpu";
        default:                                     return "other";
    }
}

}  // namespace

const char* vkResultName(VkResult result) {
    switch (result) {
        case VK_SUCCESS:                        return "VK_SUCCESS";
        case VK_NOT_READY:                      return "VK_NOT_READY";
        case VK_TIMEOUT:                        return "VK_TIMEOUT";
        case VK_INCOMPLETE:                     return "VK_INCOMPLETE";
        case VK_SUBOPTIMAL_KHR:                 return "VK_SUBOPTIMAL_KHR";
        case VK_ERROR_OUT_OF_HOST_MEMORY:       return "VK_ERROR_OUT_OF_HOST_MEMORY";
        case VK_ERROR_OUT_OF_DEVICE_MEMORY:     return "VK_ERROR_OUT_OF_DEVICE_MEMORY";
        case VK_ERROR_INITIALIZATION_FAILED:    return "VK_ERROR_INITIALIZATION_FAILED";
        case VK_ERROR_DEVICE_LOST:              return "VK_ERROR_DEVICE_LOST";
        case VK_ERROR_LAYER_NOT_PRESENT:        return "VK_ERROR_LAYER_NOT_PRESENT";
        case VK_ERROR_EXTENSION_NOT_PRESENT:    return "VK_ERROR_EXTENSION_NOT_PRESENT";
        case VK_ERROR_FEATURE_NOT_PRESENT:      return "VK_ERROR_FEATURE_NOT_PRESENT";
        case VK_ERROR_INCOMPATIBLE_DRIVER:      return "VK_ERROR_INCOMPATIBLE_DRIVER";
        case VK_ERROR_SURFACE_LOST_KHR:         return "VK_ERROR_SURFACE_LOST_KHR";
        case VK_ERROR_OUT_OF_DATE_KHR:          return "VK_ERROR_OUT_OF_DATE_KHR";
        default:                                return "VK_ERROR_<unmapped>";
    }
}

void vkCheck(VkResult result, const char* what) {
    if (result == VK_SUCCESS) {
        return;
    }
    // Device loss is the failure mode the design review flags for long deep-zoom
    // dispatches (§10 P1); call it out explicitly so it is never mistaken for a
    // generic init failure.
    if (result == VK_ERROR_DEVICE_LOST) {
        log::error("{} failed with VK_ERROR_DEVICE_LOST (GPU reset / TDR)", what);
    }
    const std::string message = std::format("{} failed: {}", what, vkResultName(result));
    log::error("{}", message);
    throw VulkanError(message);
}

VulkanContext::~VulkanContext() {
    destroy();
}

void VulkanContext::init(HWND hwnd) {
    createInstance();
    createDebugMessenger();
    createSurface(hwnd);
    pickPhysicalDevice();
    createDevice();
}

void VulkanContext::createInstance() {
    if constexpr (kWantValidation) {
        validationEnabled_ = validationLayerAvailable();
        if (!validationEnabled_) {
            log::warn("validation layers requested but {} is not installed", kValidationLayer);
        }
    }

    VkApplicationInfo appInfo{};
    appInfo.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    appInfo.pApplicationName = "Mandelbrot Explorer";
    appInfo.applicationVersion = VK_MAKE_VERSION(0, 1, 0);
    appInfo.pEngineName = "mex";
    appInfo.engineVersion = VK_MAKE_VERSION(0, 1, 0);
    appInfo.apiVersion = VK_API_VERSION_1_2;

    std::vector<const char*> extensions{
        VK_KHR_SURFACE_EXTENSION_NAME,
        VK_KHR_WIN32_SURFACE_EXTENSION_NAME,
    };
    std::vector<const char*> layers;
    if (validationEnabled_) {
        extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
        layers.push_back(kValidationLayer);
    }

    VkInstanceCreateInfo createInfo{};
    createInfo.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    createInfo.pApplicationInfo = &appInfo;
    createInfo.enabledExtensionCount = static_cast<uint32_t>(extensions.size());
    createInfo.ppEnabledExtensionNames = extensions.data();
    createInfo.enabledLayerCount = static_cast<uint32_t>(layers.size());
    createInfo.ppEnabledLayerNames = layers.empty() ? nullptr : layers.data();

    // Chaining the messenger info covers instance creation/destruction itself.
    VkDebugUtilsMessengerCreateInfoEXT messengerInfo = debugMessengerInfo();
    if (validationEnabled_) {
        createInfo.pNext = &messengerInfo;
    }

    vkCheck(vkCreateInstance(&createInfo, nullptr, &instance_), "vkCreateInstance");
    log::info("Vulkan instance created (API 1.2, validation {})",
              validationEnabled_ ? "on" : "off");
}

void VulkanContext::createDebugMessenger() {
    if (!validationEnabled_) {
        return;
    }
    auto create = reinterpret_cast<PFN_vkCreateDebugUtilsMessengerEXT>(
        vkGetInstanceProcAddr(instance_, "vkCreateDebugUtilsMessengerEXT"));
    if (!create) {
        log::warn("vkCreateDebugUtilsMessengerEXT unavailable; messages limited to instance scope");
        return;
    }
    const VkDebugUtilsMessengerCreateInfoEXT info = debugMessengerInfo();
    vkCheck(create(instance_, &info, nullptr, &debugMessenger_),
            "vkCreateDebugUtilsMessengerEXT");
}

void VulkanContext::createSurface(HWND hwnd) {
    VkWin32SurfaceCreateInfoKHR info{};
    info.sType = VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR;
    info.hinstance = reinterpret_cast<HINSTANCE>(GetWindowLongPtrW(hwnd, GWLP_HINSTANCE));
    info.hwnd = hwnd;
    vkCheck(vkCreateWin32SurfaceKHR(instance_, &info, nullptr, &surface_),
            "vkCreateWin32SurfaceKHR");
}

void VulkanContext::pickPhysicalDevice() {
    uint32_t count = 0;
    vkCheck(vkEnumeratePhysicalDevices(instance_, &count, nullptr), "vkEnumeratePhysicalDevices");
    if (count == 0) {
        throw VulkanError("No Vulkan-capable GPU found.");
    }
    std::vector<VkPhysicalDevice> devices(count);
    vkCheck(vkEnumeratePhysicalDevices(instance_, &count, devices.data()),
            "vkEnumeratePhysicalDevices");

    VkPhysicalDevice best = VK_NULL_HANDLE;
    uint32_t bestFamily = UINT32_MAX;
    int bestScore = -1;
    GpuInfo bestInfo;

    for (VkPhysicalDevice device : devices) {
        VkPhysicalDeviceProperties properties{};
        vkGetPhysicalDeviceProperties(device, &properties);

        VkPhysicalDeviceFeatures features{};
        vkGetPhysicalDeviceFeatures(device, &features);

        const bool hasSwapchain = deviceHasExtension(device, VK_KHR_SWAPCHAIN_EXTENSION_NAME);
        const uint32_t family = hasSwapchain ? findQueueFamily(device, surface_) : UINT32_MAX;
        const bool usable = hasSwapchain && family != UINT32_MAX;

        log::info("GPU candidate: {} ({}, API {}.{}.{}) swapchain={} queue={} fp64={}",
                  properties.deviceName,
                  deviceTypeName(properties.deviceType),
                  VK_VERSION_MAJOR(properties.apiVersion),
                  VK_VERSION_MINOR(properties.apiVersion),
                  VK_VERSION_PATCH(properties.apiVersion),
                  hasSwapchain ? "yes" : "no",
                  family == UINT32_MAX ? -1 : static_cast<int>(family),
                  features.shaderFloat64 ? "yes" : "no");

        if (!usable) {
            continue;
        }

        int score = 0;
        if (properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU) {
            score += 1000;
        } else if (properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU) {
            score += 100;
        }
        if (features.shaderFloat64) {
            score += 500;  // Needed by the perturbation shader in milestone 5.
        }

        if (score > bestScore) {
            bestScore = score;
            best = device;
            bestFamily = family;
            bestInfo.name = properties.deviceName;
            bestInfo.type = properties.deviceType;
            bestInfo.apiVersion = properties.apiVersion;
            bestInfo.shaderFloat64 = features.shaderFloat64 != VK_FALSE;
        }
    }

    if (best == VK_NULL_HANDLE) {
        throw VulkanError(
            "No GPU supports VK_KHR_swapchain with a graphics+compute+present queue.");
    }

    physicalDevice_ = best;
    queueFamily_ = bestFamily;
    gpu_ = bestInfo;

    log::info("Selected GPU: {} (queue family {})", gpu_.name, queueFamily_);
    if (!gpu_.shaderFloat64) {
        log::warn(
            "Selected GPU reports no shaderFloat64. Milestones 1-4 are unaffected; "
            "the perturbation shader will need the scaled-float32 path (design §10 P1).");
    }
}

void VulkanContext::createDevice() {
    const float priority = 1.0f;
    VkDeviceQueueCreateInfo queueInfo{};
    queueInfo.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
    queueInfo.queueFamilyIndex = queueFamily_;
    queueInfo.queueCount = 1;
    queueInfo.pQueuePriorities = &priority;

    VkPhysicalDeviceFeatures features{};
    features.shaderFloat64 = gpu_.shaderFloat64 ? VK_TRUE : VK_FALSE;

    const char* extensions[] = {VK_KHR_SWAPCHAIN_EXTENSION_NAME};

    VkDeviceCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    info.queueCreateInfoCount = 1;
    info.pQueueCreateInfos = &queueInfo;
    info.enabledExtensionCount = 1;
    info.ppEnabledExtensionNames = extensions;
    info.pEnabledFeatures = &features;

    vkCheck(vkCreateDevice(physicalDevice_, &info, nullptr, &device_), "vkCreateDevice");
    vkGetDeviceQueue(device_, queueFamily_, 0, &queue_);

    createTransientPool();
}

void VulkanContext::createTransientPool() {
    VkCommandPoolCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    info.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
    info.queueFamilyIndex = queueFamily_;
    vkCheck(vkCreateCommandPool(device_, &info, nullptr, &transientPool_),
            "vkCreateCommandPool(transient)");
}

uint32_t VulkanContext::findMemoryType(uint32_t typeBits, VkMemoryPropertyFlags properties) const {
    VkPhysicalDeviceMemoryProperties memory{};
    vkGetPhysicalDeviceMemoryProperties(physicalDevice_, &memory);
    for (uint32_t i = 0; i < memory.memoryTypeCount; ++i) {
        const bool typeAllowed = (typeBits & (1u << i)) != 0;
        const bool hasProperties =
            (memory.memoryTypes[i].propertyFlags & properties) == properties;
        if (typeAllowed && hasProperties) {
            return i;
        }
    }
    throw VulkanError("No memory type satisfies the requested properties.");
}

void VulkanContext::submitImmediate(const std::function<void(VkCommandBuffer)>& record) {
    VkCommandBufferAllocateInfo allocInfo{};
    allocInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    allocInfo.commandPool = transientPool_;
    allocInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    allocInfo.commandBufferCount = 1;

    VkCommandBuffer cmd = VK_NULL_HANDLE;
    vkCheck(vkAllocateCommandBuffers(device_, &allocInfo, &cmd), "vkAllocateCommandBuffers");

    VkCommandBufferBeginInfo beginInfo{};
    beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkCheck(vkBeginCommandBuffer(cmd, &beginInfo), "vkBeginCommandBuffer(immediate)");

    record(cmd);

    vkCheck(vkEndCommandBuffer(cmd), "vkEndCommandBuffer(immediate)");

    VkSubmitInfo submit{};
    submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    submit.commandBufferCount = 1;
    submit.pCommandBuffers = &cmd;
    vkCheck(vkQueueSubmit(queue_, 1, &submit, VK_NULL_HANDLE), "vkQueueSubmit(immediate)");
    vkCheck(vkQueueWaitIdle(queue_), "vkQueueWaitIdle(immediate)");

    vkFreeCommandBuffers(device_, transientPool_, 1, &cmd);
}

VkShaderModule VulkanContext::createShaderModule(const uint32_t* code, size_t byteCount) const {
    VkShaderModuleCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
    info.codeSize = byteCount;
    info.pCode = code;

    VkShaderModule module = VK_NULL_HANDLE;
    vkCheck(vkCreateShaderModule(device_, &info, nullptr, &module), "vkCreateShaderModule");
    return module;
}

void VulkanContext::destroy() {
    if (device_ && transientPool_) {
        vkDestroyCommandPool(device_, transientPool_, nullptr);
        transientPool_ = VK_NULL_HANDLE;
    }
    if (device_) {
        vkDestroyDevice(device_, nullptr);
        device_ = VK_NULL_HANDLE;
        queue_ = VK_NULL_HANDLE;
    }
    if (surface_) {
        vkDestroySurfaceKHR(instance_, surface_, nullptr);
        surface_ = VK_NULL_HANDLE;
    }
    if (debugMessenger_) {
        auto destroyMessenger = reinterpret_cast<PFN_vkDestroyDebugUtilsMessengerEXT>(
            vkGetInstanceProcAddr(instance_, "vkDestroyDebugUtilsMessengerEXT"));
        if (destroyMessenger) {
            destroyMessenger(instance_, debugMessenger_, nullptr);
        }
        debugMessenger_ = VK_NULL_HANDLE;
    }
    if (instance_) {
        vkDestroyInstance(instance_, nullptr);
        instance_ = VK_NULL_HANDLE;
    }
    physicalDevice_ = VK_NULL_HANDLE;
    queueFamily_ = UINT32_MAX;
}

}  // namespace mex
