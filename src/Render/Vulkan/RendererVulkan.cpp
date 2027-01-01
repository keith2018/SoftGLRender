/*
 * SoftGLRender
 * @author 	: keith@robot9.me
 *
 */

#include <cstdint>
#include "RendererVulkan.h"
#include <algorithm>
#include "Base/Logger.h"
#include "TextureVulkan.h"
#include "UniformVulkan.h"
#include "VertexVulkan.h"

namespace SoftGL {

bool RendererVulkan::isAvailable() {
  return VKContext::isRuntimeAvailable();
}

bool RendererVulkan::create() {
#ifdef DEBUG
  bool debugOutput = true;
#else
  bool debugOutput = false;
#endif
  if (!vkCtx_.create(debugOutput)) {
    return false;
  }

  const auto &features = vkCtx_.getPhysicalDeviceFeatures();
  caps_.reverseZ = true;
  caps_.depthZeroToOne = true;
  caps_.wideLines = (features.wideLines == VK_TRUE);
  caps_.wireframe = (features.fillModeNonSolid == VK_TRUE);
  return true;
}

void RendererVulkan::destroy() {
  vkCtx_.destroy();
}

// resources
std::shared_ptr<FrameBuffer> RendererVulkan::createFrameBuffer(bool offscreen) {
  return std::make_shared<FrameBufferVulkan>(vkCtx_, offscreen);
}

std::shared_ptr<Texture> RendererVulkan::createTexture(const TextureDesc &desc) {
  switch (desc.type) {
    case TextureType_2D:
    case TextureType_CUBE:
      return std::make_shared<TextureVulkan>(vkCtx_, desc);
  }
  return nullptr;
}

std::shared_ptr<VertexArrayObject> RendererVulkan::createVertexArrayObject(const VertexArray &vertexArray) {
  return std::make_shared<VertexArrayObjectVulkan>(vkCtx_, vertexArray);
}

std::shared_ptr<ShaderProgram> RendererVulkan::createShaderProgram() {
  return std::make_shared<ShaderProgramVulkan>(vkCtx_);
}

std::shared_ptr<PipelineStates> RendererVulkan::createPipelineStates(const RenderStates &renderStates) {
  return std::make_shared<PipelineStatesVulkan>(vkCtx_, renderStates);
}

std::shared_ptr<UniformBlock> RendererVulkan::createUniformBlock(const std::string &name, int size) {
  return std::make_shared<UniformBlockVulkan>(vkCtx_, name, size);
}

std::shared_ptr<UniformSampler> RendererVulkan::createUniformSampler(const std::string &name, const TextureDesc &desc) {
  return std::make_shared<UniformSamplerVulkan>(vkCtx_, name, desc.type, desc.format);
}

// pipeline
void RendererVulkan::beginFrame() {
  if (inFrame_) {
    return;
  }
  inFrame_ = true;
  semaphoresWait_.clear();
  semaphoresSignal_.clear();
  drawCmd_ = vkCtx_.beginFrame();
}

void RendererVulkan::endFrame() {
  if (!inFrame_) {
    return;
  }
  vkCtx_.endFrame(semaphoresWait_, semaphoresSignal_);
  drawCmd_ = VK_NULL_HANDLE;
  inFrame_ = false;
  autoFrame_ = false;
}

void RendererVulkan::beginRenderPass(const std::shared_ptr<FrameBuffer> &frameBuffer, const ClearStates &states) {
  if (!frameBuffer) {
    return;
  }

  // Allow standalone beginRenderPass()/endRenderPass() calls outside an explicit frame (e.g. IBL precompute)
  if (!inFrame_) {
    beginFrame();
    autoFrame_ = true;
  }

  fbo_ = dynamic_cast<FrameBufferVulkan *>(frameBuffer.get());
  if (!fbo_ || !fbo_->create(states)) {
    LOGE("RendererVulkan init framebuffer failed");
    return;
  }

  clearValues_.clear();
  if (fbo_->isColorReady()) {
    VkClearValue colorClear{};
    colorClear.color = {{states.clearColor.r, states.clearColor.g, states.clearColor.b, states.clearColor.a}};
    clearValues_.push_back(colorClear);
  }
  if (fbo_->isDepthReady()) {
    VkClearValue depthClear{};
    depthClear.depthStencil = {states.clearDepth, 0};
    clearValues_.push_back(depthClear);
  }

  fbo_->transitionLayoutBeginPass(drawCmd_);

  VkRenderPassBeginInfo renderPassInfo{};
  renderPassInfo.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
  renderPassInfo.renderPass = fbo_->getRenderPass();
  renderPassInfo.framebuffer = fbo_->getVkFramebuffer();
  renderPassInfo.renderArea.offset = {0, 0};
  renderPassInfo.renderArea.extent = {fbo_->width(), fbo_->height()};
  renderPassInfo.clearValueCount = static_cast<uint32_t>(clearValues_.size());
  renderPassInfo.pClearValues = clearValues_.data();

  vkCmdBeginRenderPass(drawCmd_, &renderPassInfo, VK_SUBPASS_CONTENTS_INLINE);
}

void RendererVulkan::setViewPort(int x, int y, int width, int height) {
  viewport_.x = static_cast<float>(x);
  viewport_.y = static_cast<float>(y);
  viewport_.width = static_cast<float>(width);
  viewport_.height = static_cast<float>(height);
  viewport_.minDepth = 0.f;
  viewport_.maxDepth = 1.f;

  scissor_.offset = {x, y};
  scissor_.extent = {static_cast<uint32_t>(std::max(0, width)),
                     static_cast<uint32_t>(std::max(0, height))};
}

void RendererVulkan::setVertexArrayObject(const std::shared_ptr<VertexArrayObject> &vao) {
  vao_ = vao ? dynamic_cast<VertexArrayObjectVulkan *>(vao.get()) : nullptr;
}

void RendererVulkan::setShaderProgram(const std::shared_ptr<ShaderProgram> &program) {
  shaderProgram_ = program ? dynamic_cast<ShaderProgramVulkan *>(program.get()) : nullptr;
}

void RendererVulkan::setShaderResources(const std::shared_ptr<ShaderResources> &resources) {
  shaderResources_ = resources.get();
}

void RendererVulkan::setPipelineStates(const std::shared_ptr<PipelineStates> &states) {
  pipelineStates_ = states ? dynamic_cast<PipelineStatesVulkan *>(states.get()) : nullptr;
}

void RendererVulkan::draw() {
  if (!fbo_ || !vao_ || !shaderProgram_ || !pipelineStates_ || drawCmd_ == VK_NULL_HANDLE) {
    return;
  }

  // Resolve pipeline & descriptors at draw time so set*() call order never matters
  auto pipeline = pipelineStates_->getOrCreate(*vao_, *shaderProgram_,
                                               fbo_->getRenderPass(),
                                               fbo_->getSampleCount(),
                                               fbo_->isColorReady());

  vkCmdBindPipeline(drawCmd_, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline.graphicsPipeline);
  vkCmdSetViewport(drawCmd_, 0, 1, &viewport_);
  vkCmdSetScissor(drawCmd_, 0, 1, &scissor_);

  VkBuffer vertexBuffers[] = {vao_->getVertexBuffer()};
  VkDeviceSize offsets[] = {0};
  vkCmdBindVertexBuffers(drawCmd_, 0, 1, vertexBuffers, offsets);
  vkCmdBindIndexBuffer(drawCmd_, vao_->getIndexBuffer(), 0, VK_INDEX_TYPE_UINT32);

  if (shaderResources_) {
    VkDescriptorSet descSet = shaderProgram_->buildDescriptorSet(*shaderResources_);
    vkCmdBindDescriptorSets(drawCmd_, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline.pipelineLayout,
                            0, 1, &descSet, 0, nullptr);
  }

  vkCmdDrawIndexed(drawCmd_, vao_->getIndicesCnt(), 1, 0, 0, 0);
}

void RendererVulkan::endRenderPass() {
  if (!fbo_ || drawCmd_ == VK_NULL_HANDLE) {
    return;
  }

  vkCmdEndRenderPass(drawCmd_);
  fbo_->transitionLayoutEndPass(drawCmd_);

  // Collect attachment interop semaphores for the frame submit (deduplicated)
  for (VkSemaphore s : fbo_->getAttachmentsSemaphoresWait()) {
    if (std::find(semaphoresWait_.begin(), semaphoresWait_.end(), s) == semaphoresWait_.end()) {
      semaphoresWait_.push_back(s);
    }
  }
  for (VkSemaphore s : fbo_->getAttachmentsSemaphoresSignal()) {
    if (std::find(semaphoresSignal_.begin(), semaphoresSignal_.end(), s) == semaphoresSignal_.end()) {
      semaphoresSignal_.push_back(s);
    }
  }

  fbo_ = nullptr;
  if (autoFrame_) {
    endFrame();
  }
}

void RendererVulkan::waitIdle() {
  if (vkCtx_.getGraphicsQueue() != VK_NULL_HANDLE) {
    VK_CHECK(vkQueueWaitIdle(vkCtx_.getGraphicsQueue()));
  }
}

}
