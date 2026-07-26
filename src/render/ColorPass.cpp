#include "render/ColorPass.h"

#include <array>

namespace {

const uint32_t kFullscreenVert[] =
#include "fullscreen.vert.inc"
    ;

const uint32_t kColorizeFrag[] =
#include "colorize.frag.inc"
    ;

}  // namespace

namespace mex {

ColorPass::~ColorPass() {
    destroy();
}

void ColorPass::init(VulkanContext& ctx, VkRenderPass renderPass) {
    ctx_ = &ctx;

    // Nearest on the iteration image: interpolating escape counts across the set
    // boundary would smear the interior mask into the exterior.
    VkSamplerCreateInfo iterationSampler{};
    iterationSampler.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    iterationSampler.magFilter = VK_FILTER_NEAREST;
    iterationSampler.minFilter = VK_FILTER_NEAREST;
    iterationSampler.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    iterationSampler.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    iterationSampler.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    iterationSampler.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    iterationSampler.borderColor = VK_BORDER_COLOR_FLOAT_OPAQUE_BLACK;
    vkCheck(vkCreateSampler(ctx_->device(), &iterationSampler, nullptr, &iterationSampler_),
            "vkCreateSampler(iteration)");

    // Linear and repeating so the palette cycles smoothly.
    VkSamplerCreateInfo paletteSampler = iterationSampler;
    paletteSampler.magFilter = VK_FILTER_LINEAR;
    paletteSampler.minFilter = VK_FILTER_LINEAR;
    paletteSampler.addressModeU = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    paletteSampler.addressModeV = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    paletteSampler.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    vkCheck(vkCreateSampler(ctx_->device(), &paletteSampler, nullptr, &paletteSampler_),
            "vkCreateSampler(palette)");

    std::array<VkDescriptorSetLayoutBinding, 2> bindings{};
    bindings[0].binding = 0;
    bindings[0].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    bindings[0].descriptorCount = 1;
    bindings[0].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    bindings[1].binding = 1;
    bindings[1].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    bindings[1].descriptorCount = 1;
    bindings[1].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;

    VkDescriptorSetLayoutCreateInfo layoutInfo{};
    layoutInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    layoutInfo.bindingCount = static_cast<uint32_t>(bindings.size());
    layoutInfo.pBindings = bindings.data();
    vkCheck(vkCreateDescriptorSetLayout(ctx_->device(), &layoutInfo, nullptr, &descriptorLayout_),
            "vkCreateDescriptorSetLayout(color)");

    VkDescriptorPoolSize poolSize{};
    poolSize.type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    poolSize.descriptorCount = 2;

    VkDescriptorPoolCreateInfo poolInfo{};
    poolInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    poolInfo.maxSets = 1;
    poolInfo.poolSizeCount = 1;
    poolInfo.pPoolSizes = &poolSize;
    vkCheck(vkCreateDescriptorPool(ctx_->device(), &poolInfo, nullptr, &descriptorPool_),
            "vkCreateDescriptorPool(color)");

    VkDescriptorSetAllocateInfo allocInfo{};
    allocInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    allocInfo.descriptorPool = descriptorPool_;
    allocInfo.descriptorSetCount = 1;
    allocInfo.pSetLayouts = &descriptorLayout_;
    vkCheck(vkAllocateDescriptorSets(ctx_->device(), &allocInfo, &descriptorSet_),
            "vkAllocateDescriptorSets(color)");

    createPipeline(renderPass);
}

void ColorPass::createPipeline(VkRenderPass renderPass) {
    VkPushConstantRange pushRange{};
    pushRange.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    pushRange.offset = 0;
    pushRange.size = sizeof(ColorPush);

    VkPipelineLayoutCreateInfo layoutInfo{};
    layoutInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    layoutInfo.setLayoutCount = 1;
    layoutInfo.pSetLayouts = &descriptorLayout_;
    layoutInfo.pushConstantRangeCount = 1;
    layoutInfo.pPushConstantRanges = &pushRange;
    vkCheck(vkCreatePipelineLayout(ctx_->device(), &layoutInfo, nullptr, &pipelineLayout_),
            "vkCreatePipelineLayout(color)");

    VkShaderModule vertexModule = ctx_->createShaderModule(kFullscreenVert, sizeof(kFullscreenVert));
    VkShaderModule fragmentModule = ctx_->createShaderModule(kColorizeFrag, sizeof(kColorizeFrag));

    std::array<VkPipelineShaderStageCreateInfo, 2> stages{};
    stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = vertexModule;
    stages[0].pName = "main";
    stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = fragmentModule;
    stages[1].pName = "main";

    // No vertex buffers: the vertex shader synthesises the triangle.
    VkPipelineVertexInputStateCreateInfo vertexInput{};
    vertexInput.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;

    VkPipelineInputAssemblyStateCreateInfo inputAssembly{};
    inputAssembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    inputAssembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

    VkPipelineViewportStateCreateInfo viewportState{};
    viewportState.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    viewportState.viewportCount = 1;
    viewportState.scissorCount = 1;

    VkPipelineRasterizationStateCreateInfo rasterization{};
    rasterization.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    rasterization.polygonMode = VK_POLYGON_MODE_FILL;
    rasterization.cullMode = VK_CULL_MODE_NONE;
    rasterization.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    rasterization.lineWidth = 1.0f;

    VkPipelineMultisampleStateCreateInfo multisample{};
    multisample.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

    VkPipelineColorBlendAttachmentState blendAttachment{};
    blendAttachment.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                                     VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
    blendAttachment.blendEnable = VK_FALSE;

    VkPipelineColorBlendStateCreateInfo blend{};
    blend.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    blend.attachmentCount = 1;
    blend.pAttachments = &blendAttachment;

    // Viewport and scissor are dynamic so a resize does not rebuild the pipeline.
    const std::array<VkDynamicState, 2> dynamicStates{VK_DYNAMIC_STATE_VIEWPORT,
                                                      VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dynamic{};
    dynamic.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    dynamic.dynamicStateCount = static_cast<uint32_t>(dynamicStates.size());
    dynamic.pDynamicStates = dynamicStates.data();

    VkGraphicsPipelineCreateInfo pipelineInfo{};
    pipelineInfo.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    pipelineInfo.stageCount = static_cast<uint32_t>(stages.size());
    pipelineInfo.pStages = stages.data();
    pipelineInfo.pVertexInputState = &vertexInput;
    pipelineInfo.pInputAssemblyState = &inputAssembly;
    pipelineInfo.pViewportState = &viewportState;
    pipelineInfo.pRasterizationState = &rasterization;
    pipelineInfo.pMultisampleState = &multisample;
    pipelineInfo.pColorBlendState = &blend;
    pipelineInfo.pDynamicState = &dynamic;
    pipelineInfo.layout = pipelineLayout_;
    pipelineInfo.renderPass = renderPass;
    pipelineInfo.subpass = 0;

    const VkResult result = vkCreateGraphicsPipelines(ctx_->device(), VK_NULL_HANDLE, 1,
                                                      &pipelineInfo, nullptr, &pipeline_);
    vkDestroyShaderModule(ctx_->device(), vertexModule, nullptr);
    vkDestroyShaderModule(ctx_->device(), fragmentModule, nullptr);
    vkCheck(result, "vkCreateGraphicsPipelines(color)");
}

void ColorPass::setInputs(VkImageView iterationView, VkImageView paletteView) {
    if (iterationView == VK_NULL_HANDLE || paletteView == VK_NULL_HANDLE) {
        inputsBound_ = false;
        return;
    }

    VkDescriptorImageInfo iterationInfo{};
    iterationInfo.sampler = iterationSampler_;
    iterationInfo.imageView = iterationView;
    iterationInfo.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;

    VkDescriptorImageInfo paletteInfo{};
    paletteInfo.sampler = paletteSampler_;
    paletteInfo.imageView = paletteView;
    paletteInfo.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;

    std::array<VkWriteDescriptorSet, 2> writes{};
    writes[0].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    writes[0].dstSet = descriptorSet_;
    writes[0].dstBinding = 0;
    writes[0].descriptorCount = 1;
    writes[0].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    writes[0].pImageInfo = &iterationInfo;
    writes[1] = writes[0];
    writes[1].dstBinding = 1;
    writes[1].pImageInfo = &paletteInfo;

    vkUpdateDescriptorSets(ctx_->device(), static_cast<uint32_t>(writes.size()), writes.data(), 0,
                           nullptr);
    inputsBound_ = true;
}

void ColorPass::record(VkCommandBuffer cmd, const ColorPush& push) {
    if (!inputsBound_) {
        return;
    }
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipelineLayout_, 0, 1,
                            &descriptorSet_, 0, nullptr);
    vkCmdPushConstants(cmd, pipelineLayout_, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(push), &push);
    vkCmdDraw(cmd, 3, 1, 0, 0);
}

void ColorPass::destroy() {
    if (!ctx_ || !ctx_->device()) {
        return;
    }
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
    if (iterationSampler_) {
        vkDestroySampler(ctx_->device(), iterationSampler_, nullptr);
        iterationSampler_ = VK_NULL_HANDLE;
    }
    if (paletteSampler_) {
        vkDestroySampler(ctx_->device(), paletteSampler_, nullptr);
        paletteSampler_ = VK_NULL_HANDLE;
    }
    inputsBound_ = false;
    ctx_ = nullptr;
}

}  // namespace mex
