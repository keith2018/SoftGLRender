/*
 * SoftGLRender
 * @author 	: keith@robot9.me
 *
 */

#include <cstdint>
#include "FramebufferVulkan.h"

namespace SoftGL {

bool FrameBufferVulkan::create(const ClearStates &states) {
  if (!isValid()) {
    return false;
  }
  clearStates_ = states;

  RenderPassKeyVK rpKey = makeRenderPassKey();
  auto rpIt = renderPassCache_.find(rpKey);
  if (rpIt != renderPassCache_.end()) {
    currRenderPass_ = rpIt->second;
  } else {
    VkRenderPass newPass = VK_NULL_HANDLE;
    if (!createVkRenderPass(newPass)) {
      return false;
    }
    renderPassCache_[rpKey] = newPass;
    currRenderPass_ = newPass;
  }

  FramebufferKeyVK fboKey = makeFramebufferKey();
  auto fboIt = fboCache_.find(fboKey);
  if (fboIt != fboCache_.end()) {
    currFbo_ = fboIt->second.framebuffer;
  } else {
    FrameBufferContainerVK newFbo{};
    if (!createVkFramebuffer(newFbo)) {
      return false;
    }
    currFbo_ = newFbo.framebuffer;
    fboCache_[fboKey] = std::move(newFbo);
  }

  return true;
}

RenderPassKeyVK FrameBufferVulkan::makeRenderPassKey() const {
  RenderPassKeyVK key{};
  key.colorReady = colorReady_;
  if (colorReady_) {
    auto *colorTex = getAttachmentColor();
    key.colorFormat = VK::cvtImageFormat(colorTex->format, colorTex->usage);
    key.colorSamples = colorTex->getSampleCount();
    key.colorMultiSample = colorTex->multiSample;
    key.colorClear = clearStates_.colorFlag;
  }
  key.depthReady = depthReady_;
  if (depthReady_) {
    auto *depthTex = getAttachmentDepth();
    key.depthFormat = VK::cvtImageFormat(depthTex->format, depthTex->usage);
    key.depthSamples = depthTex->getSampleCount();
    key.depthMultiSample = depthTex->multiSample;
    key.depthClear = clearStates_.depthFlag;
  }
  return key;
}

FramebufferKeyVK FrameBufferVulkan::makeFramebufferKey() const {
  FramebufferKeyVK key{};
  key.renderPass = currRenderPass_;
  key.width = width_;
  key.height = height_;
  key.colorReady = colorReady_;
  if (colorReady_) {
    key.colorTexId = getAttachmentColor()->getId();
    key.colorLayer = colorAttachment_.layer;
    key.colorLevel = colorAttachment_.level;
  }
  key.depthReady = depthReady_;
  if (depthReady_) {
    key.depthTexId = getAttachmentDepth()->getId();
    key.depthLayer = depthAttachment_.layer;
    key.depthLevel = depthAttachment_.level;
  }
  return key;
}

bool FrameBufferVulkan::createVkRenderPass(VkRenderPass &renderPass) {
  VkAttachmentReference colorRef{VK_ATTACHMENT_UNUSED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
  VkAttachmentReference depthRef{VK_ATTACHMENT_UNUSED, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
  VkAttachmentReference resolveRef{VK_ATTACHMENT_UNUSED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};

  std::vector<VkAttachmentDescription> attachments;
  if (colorReady_) {
    auto *colorTex = getAttachmentColor();
    VkAttachmentDescription desc{};
    desc.format = VK::cvtImageFormat(colorTex->format, colorTex->usage);
    desc.samples = colorTex->getSampleCount();
    desc.loadOp = clearStates_.colorFlag ? VK_ATTACHMENT_LOAD_OP_CLEAR
                                         : (colorTex->multiSample ? VK_ATTACHMENT_LOAD_OP_DONT_CARE
                                                                  : VK_ATTACHMENT_LOAD_OP_LOAD);
    desc.storeOp = colorTex->multiSample ? VK_ATTACHMENT_STORE_OP_DONT_CARE : VK_ATTACHMENT_STORE_OP_STORE;
    desc.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    desc.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    desc.initialLayout = (desc.loadOp == VK_ATTACHMENT_LOAD_OP_LOAD)
                             ? VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL
                             : VK_IMAGE_LAYOUT_UNDEFINED;
    desc.finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

    colorRef.attachment = static_cast<uint32_t>(attachments.size());
    attachments.push_back(desc);
  }

  if (depthReady_) {
    auto *depthTex = getAttachmentDepth();
    VkAttachmentDescription desc{};
    desc.format = VK::cvtImageFormat(depthTex->format, depthTex->usage);
    desc.samples = depthTex->getSampleCount();
    desc.loadOp = clearStates_.depthFlag ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    desc.storeOp = depthTex->multiSample ? VK_ATTACHMENT_STORE_OP_DONT_CARE : VK_ATTACHMENT_STORE_OP_STORE;
    desc.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    desc.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    desc.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    desc.finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

    depthRef.attachment = static_cast<uint32_t>(attachments.size());
    attachments.push_back(desc);
  }

  if (colorReady_ && getAttachmentColor()->multiSample) {
    auto *colorTex = getAttachmentColor();
    VkAttachmentDescription desc{};
    desc.format = VK::cvtImageFormat(colorTex->format, colorTex->usage);
    desc.samples = VK_SAMPLE_COUNT_1_BIT;
    desc.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    desc.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    desc.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    desc.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    desc.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    desc.finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

    resolveRef.attachment = static_cast<uint32_t>(attachments.size());
    attachments.push_back(desc);
  }

  VkSubpassDescription subpass{};
  subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
  subpass.colorAttachmentCount = colorReady_ ? 1 : 0;
  subpass.pColorAttachments = colorReady_ ? &colorRef : nullptr;
  subpass.pDepthStencilAttachment = depthReady_ ? &depthRef : nullptr;
  subpass.pResolveAttachments = (resolveRef.attachment != VK_ATTACHMENT_UNUSED) ? &resolveRef : nullptr;

  VkRenderPassCreateInfo renderPassInfo{};
  renderPassInfo.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
  renderPassInfo.attachmentCount = static_cast<uint32_t>(attachments.size());
  renderPassInfo.pAttachments = attachments.data();
  renderPassInfo.subpassCount = 1;
  renderPassInfo.pSubpasses = &subpass;

  VK_CHECK(vkCreateRenderPass(device_, &renderPassInfo, nullptr, &renderPass));
  return renderPass != VK_NULL_HANDLE;
}

bool FrameBufferVulkan::createVkFramebuffer(FrameBufferContainerVK &fbo) {
  fbo.attachments.clear();

  if (colorReady_) {
    auto *texColor = getAttachmentColor();
    fbo.attachments.push_back(
        texColor->createAttachmentView(VK_IMAGE_ASPECT_COLOR_BIT, colorAttachment_.layer, colorAttachment_.level));
  }
  if (depthReady_) {
    auto *texDepth = getAttachmentDepth();
    fbo.attachments.push_back(
        texDepth->createAttachmentView(VK_IMAGE_ASPECT_DEPTH_BIT, depthAttachment_.layer, depthAttachment_.level));
  }
  if (colorReady_ && isMultiSample()) {
    auto *texColor = getAttachmentColor();
    fbo.attachments.push_back(texColor->createResolveView());
  }

  VkFramebufferCreateInfo fbInfo{};
  fbInfo.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
  fbInfo.renderPass = currRenderPass_;
  fbInfo.attachmentCount = static_cast<uint32_t>(fbo.attachments.size());
  fbInfo.pAttachments = fbo.attachments.data();
  fbInfo.width = width_;
  fbInfo.height = height_;
  fbInfo.layers = 1;
  VK_CHECK(vkCreateFramebuffer(device_, &fbInfo, nullptr, &fbo.framebuffer));
  return fbo.framebuffer != VK_NULL_HANDLE;
}

void FrameBufferVulkan::transitionLayoutBeginPass(VkCommandBuffer cmdBuffer) {
  if (colorReady_) {
    auto *colorTex = getAttachmentColor();
    bool preserveContents = !clearStates_.colorFlag && !colorTex->multiSample;
    if (preserveContents || (isOffscreen() && (colorTex->usage & TextureUsage_Sampler))) {
      colorTex->transitionLayout(cmdBuffer, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                                 colorAttachment_.layer, 1, colorAttachment_.level, 1);
    } else {
      // RenderPass transitions from initialLayout=UNDEFINED to COLOR_ATTACHMENT_OPTIMAL
      colorTex->setLayout(colorAttachment_.layer, colorAttachment_.level, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    }
    if (colorTex->multiSample) {
      colorTex->setResolveLayout(VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    }
  }

  if (depthReady_) {
    auto *depthTex = getAttachmentDepth();
    if (isOffscreen() && (depthTex->usage & TextureUsage_Sampler)) {
      depthTex->transitionLayout(cmdBuffer, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
                                 depthAttachment_.layer, 1, depthAttachment_.level, 1);
    } else {
      depthTex->setLayout(depthAttachment_.layer, depthAttachment_.level,
                          VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
    }
  }
}

void FrameBufferVulkan::transitionLayoutEndPass(VkCommandBuffer cmdBuffer) {
  if (!isOffscreen()) {
    return;
  }

  if (colorReady_) {
    auto *colorTex = getAttachmentColor();
    if (colorTex->usage & TextureUsage_Sampler) {
      colorTex->transitionLayout(cmdBuffer, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                                 colorAttachment_.layer, 1, colorAttachment_.level, 1);
    }
  }

  if (depthReady_) {
    auto *depthTex = getAttachmentDepth();
    if (depthTex->usage & TextureUsage_Sampler) {
      depthTex->transitionLayout(cmdBuffer, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                                 depthAttachment_.layer, 1, depthAttachment_.level, 1);
    }
  }
}

std::vector<VkSemaphore> FrameBufferVulkan::getAttachmentsSemaphoresWait() {
  std::vector<VkSemaphore> sems;
  if (colorReady_) {
    VkSemaphore s = getAttachmentColor()->getSemaphoreWait();
    if (s != VK_NULL_HANDLE) sems.push_back(s);
  }
  if (depthReady_) {
    VkSemaphore s = getAttachmentDepth()->getSemaphoreWait();
    if (s != VK_NULL_HANDLE) sems.push_back(s);
  }
  return sems;
}

std::vector<VkSemaphore> FrameBufferVulkan::getAttachmentsSemaphoresSignal() {
  std::vector<VkSemaphore> sems;
  if (colorReady_) {
    VkSemaphore s = getAttachmentColor()->getSemaphoreSignal();
    if (s != VK_NULL_HANDLE) sems.push_back(s);
  }
  if (depthReady_) {
    VkSemaphore s = getAttachmentDepth()->getSemaphoreSignal();
    if (s != VK_NULL_HANDLE) sems.push_back(s);
  }
  return sems;
}

}
