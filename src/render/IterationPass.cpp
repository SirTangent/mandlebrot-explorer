#include "render/IterationPass.h"

#include "util/Log.h"

#include <cstring>

namespace {

const uint32_t kMandelbrotComp[] =
#include "mandelbrot.comp.inc"
    ;

constexpr uint32_t kWorkgroupSize = 8;

// Room for 4096 orbit points before the first growth; large enough that the
// default view never reallocates.
constexpr VkDeviceSize kInitialOrbitBytes = 4096 * 16;

}  // namespace

namespace mex {

IterationPass::~IterationPass() {
    destroy();
}

void IterationPass::init(VulkanContext& ctx) {
    ctx_ = &ctx;
    createPipeline();
    // The descriptor has to point at a real buffer from the start, even before
    // the first orbit arrives.
    ensureOrbitCapacity(kInitialOrbitBytes);
}

void IterationPass::createPipeline() {
    VkDescriptorSetLayoutBinding bindings[2]{};
    bindings[0].binding = 0;
    bindings[0].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
    bindings[0].descriptorCount = 1;
    bindings[0].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
    bindings[1].binding = 1;
    bindings[1].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    bindings[1].descriptorCount = 1;
    bindings[1].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;

    VkDescriptorSetLayoutCreateInfo layoutInfo{};
    layoutInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    layoutInfo.bindingCount = 2;
    layoutInfo.pBindings = bindings;
    vkCheck(vkCreateDescriptorSetLayout(ctx_->device(), &layoutInfo, nullptr, &descriptorLayout_),
            "vkCreateDescriptorSetLayout(iteration)");

    VkDescriptorPoolSize poolSizes[2]{};
    poolSizes[0].type = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
    poolSizes[0].descriptorCount = 1;
    poolSizes[1].type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    poolSizes[1].descriptorCount = 1;

    VkDescriptorPoolCreateInfo poolInfo{};
    poolInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    poolInfo.maxSets = 1;
    poolInfo.poolSizeCount = 2;
    poolInfo.pPoolSizes = poolSizes;
    vkCheck(vkCreateDescriptorPool(ctx_->device(), &poolInfo, nullptr, &descriptorPool_),
            "vkCreateDescriptorPool(iteration)");

    VkDescriptorSetAllocateInfo allocInfo{};
    allocInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    allocInfo.descriptorPool = descriptorPool_;
    allocInfo.descriptorSetCount = 1;
    allocInfo.pSetLayouts = &descriptorLayout_;
    vkCheck(vkAllocateDescriptorSets(ctx_->device(), &allocInfo, &descriptorSet_),
            "vkAllocateDescriptorSets(iteration)");

    VkPushConstantRange pushRange{};
    pushRange.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
    pushRange.offset = 0;
    pushRange.size = sizeof(IterationPush);

    VkPipelineLayoutCreateInfo pipelineLayoutInfo{};
    pipelineLayoutInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    pipelineLayoutInfo.setLayoutCount = 1;
    pipelineLayoutInfo.pSetLayouts = &descriptorLayout_;
    pipelineLayoutInfo.pushConstantRangeCount = 1;
    pipelineLayoutInfo.pPushConstantRanges = &pushRange;
    vkCheck(vkCreatePipelineLayout(ctx_->device(), &pipelineLayoutInfo, nullptr, &pipelineLayout_),
            "vkCreatePipelineLayout(iteration)");

    VkShaderModule module = ctx_->createShaderModule(kMandelbrotComp, sizeof(kMandelbrotComp));

    VkPipelineShaderStageCreateInfo stage{};
    stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
    stage.module = module;
    stage.pName = "main";

    VkComputePipelineCreateInfo pipelineInfo{};
    pipelineInfo.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
    pipelineInfo.stage = stage;
    pipelineInfo.layout = pipelineLayout_;

    const VkResult result = vkCreateComputePipelines(ctx_->device(), VK_NULL_HANDLE, 1,
                                                     &pipelineInfo, nullptr, &pipeline_);
    vkDestroyShaderModule(ctx_->device(), module, nullptr);
    vkCheck(result, "vkCreateComputePipelines(iteration)");
}

void IterationPass::destroyImage() {
    if (!ctx_ || !ctx_->device()) {
        return;
    }
    if (imageView_) {
        vkDestroyImageView(ctx_->device(), imageView_, nullptr);
        imageView_ = VK_NULL_HANDLE;
    }
    if (image_) {
        vkDestroyImage(ctx_->device(), image_, nullptr);
        image_ = VK_NULL_HANDLE;
    }
    if (memory_) {
        vkFreeMemory(ctx_->device(), memory_, nullptr);
        memory_ = VK_NULL_HANDLE;
    }
    extent_ = {0, 0};
    layout_ = VK_IMAGE_LAYOUT_UNDEFINED;
}

void IterationPass::resize(uint32_t width, uint32_t height) {
    destroyImage();
    if (width == 0 || height == 0) {
        return;
    }

    VkImageCreateInfo imageInfo{};
    imageInfo.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    imageInfo.imageType = VK_IMAGE_TYPE_2D;
    imageInfo.format = VK_FORMAT_R32_SFLOAT;
    imageInfo.extent = {width, height, 1};
    imageInfo.mipLevels = 1;
    imageInfo.arrayLayers = 1;
    imageInfo.samples = VK_SAMPLE_COUNT_1_BIT;
    imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
    imageInfo.usage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    imageInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    vkCheck(vkCreateImage(ctx_->device(), &imageInfo, nullptr, &image_),
            "vkCreateImage(iteration)");

    VkMemoryRequirements requirements{};
    vkGetImageMemoryRequirements(ctx_->device(), image_, &requirements);

    VkMemoryAllocateInfo allocInfo{};
    allocInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    allocInfo.allocationSize = requirements.size;
    allocInfo.memoryTypeIndex =
        ctx_->findMemoryType(requirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    vkCheck(vkAllocateMemory(ctx_->device(), &allocInfo, nullptr, &memory_),
            "vkAllocateMemory(iteration)");
    vkCheck(vkBindImageMemory(ctx_->device(), image_, memory_, 0), "vkBindImageMemory(iteration)");

    VkImageViewCreateInfo viewInfo{};
    viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    viewInfo.image = image_;
    viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
    viewInfo.format = VK_FORMAT_R32_SFLOAT;
    viewInfo.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    viewInfo.subresourceRange.levelCount = 1;
    viewInfo.subresourceRange.layerCount = 1;
    vkCheck(vkCreateImageView(ctx_->device(), &viewInfo, nullptr, &imageView_),
            "vkCreateImageView(iteration)");

    extent_ = {width, height};
    updateDescriptor();
}

void IterationPass::updateDescriptor() {
    VkDescriptorImageInfo imageInfo{};
    imageInfo.imageView = imageView_;
    imageInfo.imageLayout = VK_IMAGE_LAYOUT_GENERAL;

    VkDescriptorBufferInfo bufferInfo{};
    bufferInfo.buffer = orbitBuffer_;
    bufferInfo.offset = 0;
    bufferInfo.range = VK_WHOLE_SIZE;

    VkWriteDescriptorSet writes[2]{};
    uint32_t count = 0;

    if (imageView_) {
        writes[count].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[count].dstSet = descriptorSet_;
        writes[count].dstBinding = 0;
        writes[count].descriptorCount = 1;
        writes[count].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
        writes[count].pImageInfo = &imageInfo;
        ++count;
    }
    if (orbitBuffer_) {
        writes[count].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[count].dstSet = descriptorSet_;
        writes[count].dstBinding = 1;
        writes[count].descriptorCount = 1;
        writes[count].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        writes[count].pBufferInfo = &bufferInfo;
        ++count;
    }
    if (count > 0) {
        vkUpdateDescriptorSets(ctx_->device(), count, writes, 0, nullptr);
    }
}

namespace {

void createBuffer(VulkanContext& ctx, VkDeviceSize size, VkBufferUsageFlags usage,
                  VkMemoryPropertyFlags properties, VkBuffer& buffer, VkDeviceMemory& memory) {
    VkBufferCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    info.size = size;
    info.usage = usage;
    info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    vkCheck(vkCreateBuffer(ctx.device(), &info, nullptr, &buffer), "vkCreateBuffer(orbit)");

    VkMemoryRequirements requirements{};
    vkGetBufferMemoryRequirements(ctx.device(), buffer, &requirements);

    VkMemoryAllocateInfo allocInfo{};
    allocInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    allocInfo.allocationSize = requirements.size;
    allocInfo.memoryTypeIndex = ctx.findMemoryType(requirements.memoryTypeBits, properties);
    vkCheck(vkAllocateMemory(ctx.device(), &allocInfo, nullptr, &memory),
            "vkAllocateMemory(orbit)");
    vkCheck(vkBindBufferMemory(ctx.device(), buffer, memory, 0), "vkBindBufferMemory(orbit)");
}

}  // namespace

void IterationPass::destroyOrbitBuffers() {
    if (!ctx_ || !ctx_->device()) {
        return;
    }
    if (orbitBuffer_) {
        vkDestroyBuffer(ctx_->device(), orbitBuffer_, nullptr);
        orbitBuffer_ = VK_NULL_HANDLE;
    }
    if (orbitMemory_) {
        vkFreeMemory(ctx_->device(), orbitMemory_, nullptr);
        orbitMemory_ = VK_NULL_HANDLE;
    }
    if (stagingBuffer_) {
        vkDestroyBuffer(ctx_->device(), stagingBuffer_, nullptr);
        stagingBuffer_ = VK_NULL_HANDLE;
    }
    if (stagingMemory_) {
        vkFreeMemory(ctx_->device(), stagingMemory_, nullptr);
        stagingMemory_ = VK_NULL_HANDLE;
    }
    orbitCapacity_ = 0;
}

void IterationPass::ensureOrbitCapacity(VkDeviceSize bytes) {
    if (bytes <= orbitCapacity_) {
        return;
    }
    // Growth is rare and always outside the frame loop, so idling is cheaper
    // than tracking the buffers for deferred deletion.
    vkDeviceWaitIdle(ctx_->device());
    destroyOrbitBuffers();

    VkDeviceSize capacity = kInitialOrbitBytes;
    while (capacity < bytes) {
        capacity *= 2;
    }

    createBuffer(*ctx_, capacity,
                 VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                 VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, orbitBuffer_, orbitMemory_);
    createBuffer(*ctx_, capacity, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                 VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                 stagingBuffer_, stagingMemory_);

    orbitCapacity_ = capacity;
    log::info("Orbit buffer capacity {} KiB ({} points)", capacity / 1024, capacity / 16);
    updateDescriptor();
}

void IterationPass::uploadOrbit(const double* points, size_t doubleCount) {
    if (!ctx_ || doubleCount == 0) {
        return;
    }
    const VkDeviceSize bytes = static_cast<VkDeviceSize>(doubleCount) * sizeof(double);
    ensureOrbitCapacity(bytes);

    void* mapped = nullptr;
    vkCheck(vkMapMemory(ctx_->device(), stagingMemory_, 0, bytes, 0, &mapped),
            "vkMapMemory(orbit staging)");
    std::memcpy(mapped, points, static_cast<size_t>(bytes));
    vkUnmapMemory(ctx_->device(), stagingMemory_);

    ctx_->submitImmediate([&](VkCommandBuffer cmd) {
        VkBufferCopy region{};
        region.size = bytes;
        vkCmdCopyBuffer(cmd, stagingBuffer_, orbitBuffer_, 1, &region);
    });
}

void IterationPass::dispatch(VkCommandBuffer cmd, const IterationPush& push) {
    // Without at least Z_0 and Z_1 the shader has nothing to iterate against,
    // so the previous image is left alone until the first orbit lands.
    if (!hasImage() || push.orbitLength < 2) {
        return;
    }

    VkImageMemoryBarrier toGeneral{};
    toGeneral.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    toGeneral.oldLayout = layout_;
    toGeneral.newLayout = VK_IMAGE_LAYOUT_GENERAL;
    toGeneral.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    toGeneral.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    toGeneral.image = image_;
    toGeneral.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    toGeneral.subresourceRange.levelCount = 1;
    toGeneral.subresourceRange.layerCount = 1;
    toGeneral.srcAccessMask =
        layout_ == VK_IMAGE_LAYOUT_UNDEFINED ? 0 : VK_ACCESS_SHADER_READ_BIT;
    toGeneral.dstAccessMask = VK_ACCESS_SHADER_WRITE_BIT;

    // Submission order plus this barrier gives the dependency on any earlier
    // frame still sampling the image in its fragment stage.
    const VkPipelineStageFlags sourceStage = layout_ == VK_IMAGE_LAYOUT_UNDEFINED
                                                 ? VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT
                                                 : VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
    vkCmdPipelineBarrier(cmd, sourceStage, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 0, nullptr, 0,
                         nullptr, 1, &toGeneral);

    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline_);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pipelineLayout_, 0, 1,
                            &descriptorSet_, 0, nullptr);
    vkCmdPushConstants(cmd, pipelineLayout_, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(push), &push);

    const uint32_t groupsX = (extent_.width + kWorkgroupSize - 1) / kWorkgroupSize;
    const uint32_t groupsY = (extent_.height + kWorkgroupSize - 1) / kWorkgroupSize;
    vkCmdDispatch(cmd, groupsX, groupsY, 1);

    VkImageMemoryBarrier toSampled = toGeneral;
    toSampled.oldLayout = VK_IMAGE_LAYOUT_GENERAL;
    toSampled.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    toSampled.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
    toSampled.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                         VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 1,
                         &toSampled);

    layout_ = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
}

void IterationPass::destroy() {
    if (!ctx_ || !ctx_->device()) {
        return;
    }
    destroyImage();
    destroyOrbitBuffers();

    if (pipeline_) {
        vkDestroyPipeline(ctx_->device(), pipeline_, nullptr);
        pipeline_ = VK_NULL_HANDLE;
    }
    if (pipelineLayout_) {
        vkDestroyPipelineLayout(ctx_->device(), pipelineLayout_, nullptr);
        pipelineLayout_ = VK_NULL_HANDLE;
    }
    if (descriptorPool_) {
        vkDestroyDescriptorPool(ctx_->device(), descriptorPool_, nullptr);
        descriptorPool_ = VK_NULL_HANDLE;
        descriptorSet_ = VK_NULL_HANDLE;
    }
    if (descriptorLayout_) {
        vkDestroyDescriptorSetLayout(ctx_->device(), descriptorLayout_, nullptr);
        descriptorLayout_ = VK_NULL_HANDLE;
    }
    ctx_ = nullptr;
}

}  // namespace mex
