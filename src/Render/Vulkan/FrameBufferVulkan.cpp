/*
 * SoftGLRender
 * @author 	: keith@robot9.me
 *
 */

#include "FramebufferVulkan.h"


namespace SoftGL {

size_t FrameBufferVulkan::getRenderPassCacheKey() {
  size_t seed = 0;
  HashUtils::hashCombine(seed, colorReady_);
  if (colorReady_) {
    auto *colorTex = getAttachmentColor();
    HashUtils::hashCombine(seed, (uint32_t) VK::cvtImageFormat(colorTex->format, colorTex->usage));
    HashUtils::hashCombine(seed, (uint32_t) colorTex->getSampleCount());
    HashUtils::hashCombine(seed, colorTex->multiSample);
    HashUtils::hashCombine(seed, clearStates_.colorFlag);
  }
  HashUtils::hashCombine(seed, depthReady_);
  if (depthReady_) {
    auto *depthTex = getAttachmentDepth();
    HashUtils::hashCombine(seed, (uint32_t) VK::cvtImageFormat(depthTex->format, depthTex->usage));
    HashUtils::hashCombine(seed, (uint32_t) depthTex->getSampleCount());
    HashUtils::hashCombine(seed, depthTex->multiSample);
    HashUtils::hashCombine(seed, clearStates_.depthFlag);
  }
  return seed;
}

size_t FrameBufferVulkan::getFramebufferCacheKey() {
  size_t seed = 0;
  HashUtils::hashCombine(seed, (void *) currRenderPass_);
  HashUtils::hashCombine(seed, width_);
  HashUtils::hashCombine(seed, height_);
  HashUtils::hashCombine(seed, colorReady_);
  if (colorReady_) {
    HashUtils::hashCombine(seed, getAttachmentColor()->getId());
    HashUtils::hashCombine(seed, colorAttachment_.layer);
    HashUtils::hashCombine(seed, colorAttachment_.level);
  }
  HashUtils::hashCombine(seed, depthReady_);
  if (depthReady_) {
    HashUtils::hashCombine(seed, getAttachmentDepth()->getId());
    HashUtils::hashCombine(seed, depthAttachment_.layer);
    HashUtils::hashCombine(seed, depthAttachment_.level);
  }
  return seed;
}

bool FrameBufferVulkan::createVkRenderPass(VkRenderPass &renderPass) {
  VkAttachmentReference colorAttachmentRef{};
  colorAttachmentRef.attachment = VK_ATTACHMENT_UNUSED;
  colorAttachmentRef.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

  VkAttachmentReference depthAttachmentRef{};
  depthAttachmentRef.attachment = VK_ATTACHMENT_UNUSED;
  depthAttachmentRef.layout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

  VkAttachmentReference resolveAttachmentRef{};
  resolveAttachmentRef.attachment = VK_ATTACHMENT_UNUSED;
  resolveAttachmentRef.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

  std::vector<VkAttachmentDescription> attachments;
  if (colorReady_) {
    auto *colorTex = getAttachmentColor();

    VkAttachmentDescription colorAttachment{};
    colorAttachment.format = VK::cvtImageFormat(colorTex->format, colorTex->usage);
    colorAttachment.samples = colorTex->getSampleCount();
    colorAttachment.loadOp = clearStates_.colorFlag ? VK_ATTACHMENT_LOAD_OP_CLEAR
                                                    : (colorTex->multiSample ? VK_ATTACHMENT_LOAD_OP_DONT_CARE
                                                                             : VK_ATTACHMENT_LOAD_OP_LOAD);
    colorAttachment.storeOp = colorTex->multiSample ? VK_ATTACHMENT_STORE_OP_DONT_CARE : VK_ATTACHMENT_STORE_OP_STORE;
    colorAttachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    colorAttachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    colorAttachment.initialLayout = (colorAttachment.loadOp == VK_ATTACHMENT_LOAD_OP_LOAD)
                                        ? VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL
                                        : VK_IMAGE_LAYOUT_UNDEFINED;
    colorAttachment.finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

    colorAttachmentRef.attachment = static_cast<uint32_t>(attachments.size());
    attachments.push_back(colorAttachment);
  }

  if (depthReady_) {
    auto *depthTex = getAttachmentDepth();

    VkAttachmentDescription depthAttachment{};
    depthAttachment.format = VK::cvtImageFormat(depthTex->format, depthTex->usage);
    depthAttachment.samples = depthTex->getSampleCount();
    depthAttachment.loadOp = clearStates_.depthFlag ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    depthAttachment.storeOp = depthTex->multiSample ? VK_ATTACHMENT_STORE_OP_DONT_CARE : VK_ATTACHMENT_STORE_OP_STORE;
    depthAttachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    depthAttachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    depthAttachment.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    depthAttachment.finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

    depthAttachmentRef.attachment = static_cast<uint32_t>(attachments.size());
    attachments.push_back(depthAttachment);
  }

  if (colorReady_) {
    auto *colorTex = getAttachmentColor();
    // color resolve
    if (colorTex->multiSample) {
      VkAttachmentDescription colorResolveAttachment{};
      colorResolveAttachment.format = VK::cvtImageFormat(colorTex->format, colorTex->usage);
      colorResolveAttachment.samples = VK_SAMPLE_COUNT_1_BIT;
      colorResolveAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
      colorResolveAttachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
      colorResolveAttachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
      colorResolveAttachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
      colorResolveAttachment.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
      colorResolveAttachment.finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

      resolveAttachmentRef.attachment = static_cast<uint32_t>(attachments.size());
      attachments.push_back(colorResolveAttachment);
    }
  }

  VkSubpassDescription subpass{};
  subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
  subpass.colorAttachmentCount = 1;
  subpass.pColorAttachments = &colorAttachmentRef;
  subpass.pDepthStencilAttachment = depthReady_ ? &depthAttachmentRef : nullptr;
  subpass.pResolveAttachments = (resolveAttachmentRef.attachment != VK_ATTACHMENT_UNUSED) ? &resolveAttachmentRef : nullptr;

  VkRenderPassCreateInfo renderPassInfo{};
  renderPassInfo.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
  renderPassInfo.attachmentCount = static_cast<uint32_t>(attachments.size());
  renderPassInfo.pAttachments = attachments.data();
  renderPassInfo.subpassCount = 1;
  renderPassInfo.pSubpasses = &subpass;
  renderPassInfo.dependencyCount = 0;

  VK_CHECK(vkCreateRenderPass(device_, &renderPassInfo, nullptr, &renderPass));
  return true;
}

bool FrameBufferVulkan::createVkFramebuffer(FrameBufferContainerVK &fbo) {
  fbo.attachments.clear();

  if (colorReady_) {
    auto *texColor = getAttachmentColor();
    fbo.attachments.push_back(texColor->createAttachmentView(VK_IMAGE_ASPECT_COLOR_BIT, colorAttachment_.layer, colorAttachment_.level));
  }
  if (depthReady_) {
    auto *texDepth = getAttachmentDepth();
    fbo.attachments.push_back(texDepth->createAttachmentView(VK_IMAGE_ASPECT_DEPTH_BIT, depthAttachment_.layer, depthAttachment_.level));
  }
  // color resolve
  if (colorReady_ && isMultiSample()) {
    auto *texColor = getAttachmentColor();
    fbo.attachments.push_back(texColor->createResolveView());
  }

  VkFramebufferCreateInfo framebufferCreateInfo{};
  framebufferCreateInfo.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
  framebufferCreateInfo.renderPass = currRenderPass_;
  framebufferCreateInfo.attachmentCount = static_cast<uint32_t>(fbo.attachments.size());
  framebufferCreateInfo.pAttachments = fbo.attachments.data();
  framebufferCreateInfo.width = width_;
  framebufferCreateInfo.height = height_;
  framebufferCreateInfo.layers = 1;
  VK_CHECK(vkCreateFramebuffer(device_, &framebufferCreateInfo, nullptr, &fbo.framebuffer));

  return true;
}

void FrameBufferVulkan::transitionLayoutBeginPass(VkCommandBuffer cmdBuffer) {
  if (!isOffscreen()) {
    return;
  }
  if (isColorReady()) {
    auto *colorTex = getAttachmentColor();

    if (colorTex->usage & TextureUsage_Sampler) {
      VkImageSubresourceRange subRange{};
      subRange.aspectMask = colorTex->getImageAspect();
      subRange.baseMipLevel = getColorAttachment().level;
      subRange.baseArrayLayer = getColorAttachment().layer;
      subRange.levelCount = 1;
      subRange.layerCount = 1;

      TextureVulkan::transitionImageLayout(cmdBuffer, colorTex->getVkImage(), subRange,
                                           0,
                                           VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                                           VK_IMAGE_LAYOUT_UNDEFINED,
                                           VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                                           VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                                           VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT);
    }
  }

  if (isDepthReady()) {
    auto *depthTex = getAttachmentDepth();

    if (depthTex->usage & TextureUsage_Sampler) {
      VkImageSubresourceRange subRange{};
      subRange.aspectMask = depthTex->getImageAspect();
      subRange.baseMipLevel = getDepthAttachment().level;
      subRange.baseArrayLayer = getDepthAttachment().layer;
      subRange.levelCount = 1;
      subRange.layerCount = 1;

      TextureVulkan::transitionImageLayout(cmdBuffer, depthTex->getVkImage(), subRange,
                                           0,
                                           VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                                           VK_IMAGE_LAYOUT_UNDEFINED,
                                           VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
                                           VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                                           VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT);
    }
  }

}

void FrameBufferVulkan::transitionLayoutEndPass(VkCommandBuffer cmdBuffer) {
  if (!isOffscreen()) {
    return;
  }
  if (isColorReady()) {
    auto *colorTex = getAttachmentColor();
    if (colorTex->usage & TextureUsage_Sampler) {
      VkImageSubresourceRange subRange{};
      subRange.aspectMask = colorTex->getImageAspect();
      subRange.baseMipLevel = getColorAttachment().level;
      subRange.baseArrayLayer = getColorAttachment().layer;
      subRange.levelCount = 1;
      subRange.layerCount = 1;

      TextureVulkan::transitionImageLayout(cmdBuffer, colorTex->getVkImage(), subRange,
                                           VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                                           VK_ACCESS_SHADER_READ_BIT,
                                           VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                                           VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                                           VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                                           VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
    }
  }

  if (isDepthReady()) {
    auto *depthTex = getAttachmentDepth();

    if (depthTex->usage & TextureUsage_Sampler) {
      VkImageSubresourceRange subRange{};
      subRange.aspectMask = depthTex->getImageAspect();
      subRange.baseMipLevel = getDepthAttachment().level;
      subRange.baseArrayLayer = getDepthAttachment().layer;
      subRange.levelCount = 1;
      subRange.layerCount = 1;

      TextureVulkan::transitionImageLayout(cmdBuffer, depthTex->getVkImage(), subRange,
                                           VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                                           VK_ACCESS_SHADER_READ_BIT,
                                           VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
                                           VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                                           VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
                                           VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
    }
  }
}

std::vector<VkSemaphore> &FrameBufferVulkan::getAttachmentsSemaphoresWait() {
  attachmentsSemaphoresWait_.clear();
  if (colorReady_) {
    auto waitSem = getAttachmentColor()->getSemaphoreWait();
    if (waitSem != VK_NULL_HANDLE) {
      attachmentsSemaphoresWait_.push_back(waitSem);
    }
  }

  if (depthReady_) {
    auto waitSem = getAttachmentDepth()->getSemaphoreWait();
    if (waitSem != VK_NULL_HANDLE) {
      attachmentsSemaphoresWait_.push_back(waitSem);
    }
  }

  return attachmentsSemaphoresWait_;
}

std::vector<VkSemaphore> &FrameBufferVulkan::getAttachmentsSemaphoresSignal() {
  attachmentsSemaphoresSignal_.clear();
  if (colorReady_) {
    auto signalSem = getAttachmentColor()->getSemaphoreSignal();
    if (signalSem != VK_NULL_HANDLE) {
      attachmentsSemaphoresSignal_.push_back(signalSem);
    }
  }

  if (depthReady_) {
    auto signalSem = getAttachmentDepth()->getSemaphoreSignal();
    if (signalSem != VK_NULL_HANDLE) {
      attachmentsSemaphoresSignal_.push_back(signalSem);
    }
  }

  return attachmentsSemaphoresSignal_;
}

}
