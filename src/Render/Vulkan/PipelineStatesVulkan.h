/*
 * SoftGLRender
 * @author 	: keith@robot9.me
 *
 */

#pragma once

#include <cstdint>
#include <unordered_map>
#include <vector>
#include "Base/HashUtils.h"
#include "EnumsVulkan.h"
#include "Render/PipelineStates.h"
#include "ShaderProgramVulkan.h"
#include "VKContext.h"
#include "VertexVulkan.h"

namespace SoftGL {

struct PipelineContainerVK {
  VkPipelineLayout pipelineLayout = VK_NULL_HANDLE;
  VkPipeline graphicsPipeline = VK_NULL_HANDLE;
};

struct PipelineKeyVK {
  int programId = -1;
  VkRenderPass renderPass = VK_NULL_HANDLE;
  VkSampleCountFlagBits sampleCount = VK_SAMPLE_COUNT_1_BIT;
  bool hasColorAttachment = false;
  size_t vertexStride = 0;
  std::vector<VertexAttributeDesc> vertexAttrs;

  bool operator==(const PipelineKeyVK &o) const {
    return programId == o.programId &&
           renderPass == o.renderPass &&
           sampleCount == o.sampleCount &&
           hasColorAttachment == o.hasColorAttachment &&
           vertexStride == o.vertexStride &&
           vertexAttrs == o.vertexAttrs;
  }
};

struct PipelineKeyVKHash {
  size_t operator()(const PipelineKeyVK &k) const {
    size_t seed = 0;
    HashUtils::hashCombine(seed, k.programId);
    HashUtils::hashCombine(seed, k.renderPass);
    HashUtils::hashCombine(seed, static_cast<uint32_t>(k.sampleCount));
    HashUtils::hashCombine(seed, k.hasColorAttachment);
    HashUtils::hashCombine(seed, k.vertexStride);
    for (const auto &attr : k.vertexAttrs) {
      HashUtils::hashCombine(seed, attr.size);
      HashUtils::hashCombine(seed, attr.stride);
      HashUtils::hashCombine(seed, attr.offset);
    }
    return seed;
  }
};

class PipelineStatesVulkan : public PipelineStates {
 public:
  PipelineStatesVulkan(VKContext &ctx, const RenderStates &states)
      : PipelineStates(states), vkCtx_(ctx) {
    device_ = ctx.device();
  }

  ~PipelineStatesVulkan() override {
    for (auto &kv : pipelineCache_) {
      vkDestroyPipeline(device_, kv.second.graphicsPipeline, nullptr);
      vkDestroyPipelineLayout(device_, kv.second.pipelineLayout, nullptr);
    }
    pipelineCache_.clear();
  }

  PipelineContainerVK getOrCreate(const VertexArrayObjectVulkan &vao,
                                  const ShaderProgramVulkan &program,
                                  VkRenderPass renderPass,
                                  VkSampleCountFlagBits sampleCount,
                                  bool hasColorAttachment) {
    PipelineKeyVK key{};
    key.programId = program.getId();
    key.renderPass = renderPass;
    key.sampleCount = sampleCount;
    key.hasColorAttachment = hasColorAttachment;
    key.vertexStride = vao.getVertexStride();
    key.vertexAttrs = vao.getVertexAttrs();

    auto it = pipelineCache_.find(key);
    if (it != pipelineCache_.end()) {
      return it->second;
    }

    PipelineContainerVK created =
        createGraphicsPipeline(vao.getVertexInputInfo(), program, renderPass, sampleCount, hasColorAttachment);
    pipelineCache_[key] = created;
    return created;
  }

 private:
  PipelineContainerVK createGraphicsPipeline(const VkPipelineVertexInputStateCreateInfo &vertexInputInfo,
                                             const ShaderProgramVulkan &program,
                                             VkRenderPass renderPass,
                                             VkSampleCountFlagBits sampleCount,
                                             bool hasColorAttachment) const {
    PipelineContainerVK ret{};

    VkPipelineInputAssemblyStateCreateInfo inputAssembly{};
    inputAssembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    inputAssembly.topology = VK::cvtPrimitiveTopology(renderStates.primitiveType);
    inputAssembly.primitiveRestartEnable = VK_FALSE;

    VkPipelineViewportStateCreateInfo viewportState{};
    viewportState.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    viewportState.viewportCount = 1;
    viewportState.scissorCount = 1;

    VkPipelineRasterizationStateCreateInfo rasterizer{};
    rasterizer.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    VkPolygonMode polygonMode = VK::cvtPolygonMode(renderStates.polygonMode);
    if (polygonMode != VK_POLYGON_MODE_FILL && !vkCtx_.getPhysicalDeviceFeatures().fillModeNonSolid) {
      polygonMode = VK_POLYGON_MODE_FILL;
    }
    rasterizer.polygonMode = polygonMode;
    rasterizer.lineWidth = vkCtx_.getPhysicalDeviceFeatures().wideLines ? renderStates.lineWidth : 1.0f;
    rasterizer.cullMode = renderStates.cullFace ? VK_CULL_MODE_BACK_BIT : VK_CULL_MODE_NONE;
    rasterizer.frontFace = VK_FRONT_FACE_CLOCKWISE;

    VkPipelineMultisampleStateCreateInfo multisampling{};
    multisampling.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    multisampling.rasterizationSamples = sampleCount;

    VkPipelineDepthStencilStateCreateInfo depthStencil{};
    depthStencil.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    depthStencil.depthTestEnable = renderStates.depthTest ? VK_TRUE : VK_FALSE;
    depthStencil.depthWriteEnable = renderStates.depthMask ? VK_TRUE : VK_FALSE;
    depthStencil.depthCompareOp = VK::cvtDepthFunc(renderStates.depthFunc);

    VkPipelineColorBlendAttachmentState colorBlendAttachment{};
    colorBlendAttachment.colorWriteMask =
        VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
    colorBlendAttachment.blendEnable = renderStates.blend ? VK_TRUE : VK_FALSE;
    colorBlendAttachment.colorBlendOp = VK::cvtBlendFunction(renderStates.blendParams.blendFuncRgb);
    colorBlendAttachment.srcColorBlendFactor = VK::cvtBlendFactor(renderStates.blendParams.blendSrcRgb);
    colorBlendAttachment.dstColorBlendFactor = VK::cvtBlendFactor(renderStates.blendParams.blendDstRgb);
    colorBlendAttachment.alphaBlendOp = VK::cvtBlendFunction(renderStates.blendParams.blendFuncAlpha);
    colorBlendAttachment.srcAlphaBlendFactor = VK::cvtBlendFactor(renderStates.blendParams.blendSrcAlpha);
    colorBlendAttachment.dstAlphaBlendFactor = VK::cvtBlendFactor(renderStates.blendParams.blendDstAlpha);

    VkPipelineColorBlendStateCreateInfo colorBlending{};
    colorBlending.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    colorBlending.attachmentCount = hasColorAttachment ? 1 : 0;
    colorBlending.pAttachments = hasColorAttachment ? &colorBlendAttachment : nullptr;

    VkDynamicState dynamicStates[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dynamicState{};
    dynamicState.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    dynamicState.dynamicStateCount = 2;
    dynamicState.pDynamicStates = dynamicStates;

    const auto &descriptorSetLayouts = program.getDescriptorSetLayouts();
    VkPipelineLayoutCreateInfo pipelineLayoutInfo{};
    pipelineLayoutInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    pipelineLayoutInfo.setLayoutCount = static_cast<uint32_t>(descriptorSetLayouts.size());
    pipelineLayoutInfo.pSetLayouts = descriptorSetLayouts.data();
    VK_CHECK(vkCreatePipelineLayout(device_, &pipelineLayoutInfo, nullptr, &ret.pipelineLayout));

    const auto &shaderStages = program.getShaderStages();
    VkGraphicsPipelineCreateInfo pipelineInfo{};
    pipelineInfo.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    pipelineInfo.stageCount = static_cast<uint32_t>(shaderStages.size());
    pipelineInfo.pStages = shaderStages.data();
    pipelineInfo.pVertexInputState = &vertexInputInfo;
    pipelineInfo.pInputAssemblyState = &inputAssembly;
    pipelineInfo.pViewportState = &viewportState;
    pipelineInfo.pRasterizationState = &rasterizer;
    pipelineInfo.pMultisampleState = &multisampling;
    pipelineInfo.pDepthStencilState = &depthStencil;
    pipelineInfo.pColorBlendState = &colorBlending;
    pipelineInfo.pDynamicState = &dynamicState;
    pipelineInfo.layout = ret.pipelineLayout;
    pipelineInfo.renderPass = renderPass;
    pipelineInfo.subpass = 0;

    VK_CHECK(vkCreateGraphicsPipelines(device_, VK_NULL_HANDLE, 1, &pipelineInfo, nullptr, &ret.graphicsPipeline));
    return ret;
  }

 private:
  VKContext &vkCtx_;
  VkDevice device_ = VK_NULL_HANDLE;
  std::unordered_map<PipelineKeyVK, PipelineContainerVK, PipelineKeyVKHash> pipelineCache_;
};

}
