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
#include "Base/UUID.h"
#include "Render/Framebuffer.h"
#include "Render/Vulkan/TextureVulkan.h"
#include "VKContext.h"

namespace SoftGL {

struct FrameBufferContainerVK {
  std::vector<VkImageView> attachments;
  VkFramebuffer framebuffer = VK_NULL_HANDLE;
};

struct RenderPassKeyVK {
  bool colorReady = false;
  VkFormat colorFormat = VK_FORMAT_UNDEFINED;
  VkSampleCountFlagBits colorSamples = VK_SAMPLE_COUNT_1_BIT;
  bool colorMultiSample = false;
  bool colorClear = false;

  bool depthReady = false;
  VkFormat depthFormat = VK_FORMAT_UNDEFINED;
  VkSampleCountFlagBits depthSamples = VK_SAMPLE_COUNT_1_BIT;
  bool depthMultiSample = false;
  bool depthClear = false;

  bool operator==(const RenderPassKeyVK &o) const {
    return colorReady == o.colorReady && colorFormat == o.colorFormat &&
           colorSamples == o.colorSamples && colorMultiSample == o.colorMultiSample &&
           colorClear == o.colorClear && depthReady == o.depthReady &&
           depthFormat == o.depthFormat && depthSamples == o.depthSamples &&
           depthMultiSample == o.depthMultiSample && depthClear == o.depthClear;
  }
};

struct RenderPassKeyVKHash {
  size_t operator()(const RenderPassKeyVK &k) const {
    size_t seed = 0;
    HashUtils::hashCombine(seed, k.colorReady);
    HashUtils::hashCombine(seed, static_cast<uint32_t>(k.colorFormat));
    HashUtils::hashCombine(seed, static_cast<uint32_t>(k.colorSamples));
    HashUtils::hashCombine(seed, k.colorMultiSample);
    HashUtils::hashCombine(seed, k.colorClear);
    HashUtils::hashCombine(seed, k.depthReady);
    HashUtils::hashCombine(seed, static_cast<uint32_t>(k.depthFormat));
    HashUtils::hashCombine(seed, static_cast<uint32_t>(k.depthSamples));
    HashUtils::hashCombine(seed, k.depthMultiSample);
    HashUtils::hashCombine(seed, k.depthClear);
    return seed;
  }
};

struct FramebufferKeyVK {
  VkRenderPass renderPass = VK_NULL_HANDLE;
  uint32_t width = 0;
  uint32_t height = 0;
  bool colorReady = false;
  int colorTexId = -1;
  uint32_t colorLayer = 0;
  uint32_t colorLevel = 0;
  bool depthReady = false;
  int depthTexId = -1;
  uint32_t depthLayer = 0;
  uint32_t depthLevel = 0;

  bool operator==(const FramebufferKeyVK &o) const {
    return renderPass == o.renderPass && width == o.width && height == o.height &&
           colorReady == o.colorReady && colorTexId == o.colorTexId &&
           colorLayer == o.colorLayer && colorLevel == o.colorLevel &&
           depthReady == o.depthReady && depthTexId == o.depthTexId &&
           depthLayer == o.depthLayer && depthLevel == o.depthLevel;
  }
};

struct FramebufferKeyVKHash {
  size_t operator()(const FramebufferKeyVK &k) const {
    size_t seed = 0;
    HashUtils::hashCombine(seed, k.renderPass);
    HashUtils::hashCombine(seed, k.width);
    HashUtils::hashCombine(seed, k.height);
    HashUtils::hashCombine(seed, k.colorReady);
    HashUtils::hashCombine(seed, k.colorTexId);
    HashUtils::hashCombine(seed, k.colorLayer);
    HashUtils::hashCombine(seed, k.colorLevel);
    HashUtils::hashCombine(seed, k.depthReady);
    HashUtils::hashCombine(seed, k.depthTexId);
    HashUtils::hashCombine(seed, k.depthLayer);
    HashUtils::hashCombine(seed, k.depthLevel);
    return seed;
  }
};

class FrameBufferVulkan : public FrameBuffer {
 public:
  FrameBufferVulkan(VKContext &ctx, bool offscreen) : FrameBuffer(offscreen), vkCtx_(ctx) {
    device_ = ctx.device();
  }

  ~FrameBufferVulkan() override {
    for (auto &kv : renderPassCache_) {
      vkDestroyRenderPass(device_, kv.second, nullptr);
    }
    for (auto &kv : fboCache_) {
      vkDestroyFramebuffer(device_, kv.second.framebuffer, nullptr);
      for (auto view : kv.second.attachments) {
        vkDestroyImageView(device_, view, nullptr);
      }
    }
  }

  int getId() const override { return uuid_.get(); }
  bool isValid() override { return colorReady_ || depthReady_; }

  void setColorAttachment(const std::shared_ptr<Texture> &color, int level) override {
    if (color == colorAttachment_.tex && static_cast<uint32_t>(level) == colorAttachment_.level) {
      return;
    }
    FrameBuffer::setColorAttachment(color, level);
    if (color) {
      width_ = color->getLevelWidth(static_cast<uint32_t>(level));
      height_ = color->getLevelHeight(static_cast<uint32_t>(level));
    }
  }

  void setColorAttachment(const std::shared_ptr<Texture> &color, CubeMapFace face, int level) override {
    if (color == colorAttachment_.tex &&
        static_cast<uint32_t>(face) == colorAttachment_.layer &&
        static_cast<uint32_t>(level) == colorAttachment_.level) {
      return;
    }
    FrameBuffer::setColorAttachment(color, face, level);
    if (color) {
      width_ = color->getLevelWidth(static_cast<uint32_t>(level));
      height_ = color->getLevelHeight(static_cast<uint32_t>(level));
    }
  }

  void setDepthAttachment(const std::shared_ptr<Texture> &depth) override {
    if (depth == depthAttachment_.tex) {
      return;
    }
    FrameBuffer::setDepthAttachment(depth);
    if (depth && !colorReady_) {
      width_ = static_cast<uint32_t>(depth->width);
      height_ = static_cast<uint32_t>(depth->height);
    }
  }

  bool create(const ClearStates &states);

  inline const ClearStates &getClearStates() const { return clearStates_; }
  inline VkRenderPass getRenderPass() const { return currRenderPass_; }
  inline VkFramebuffer getVkFramebuffer() const { return currFbo_; }
  inline uint32_t width() const { return width_; }
  inline uint32_t height() const { return height_; }

  inline VkSampleCountFlagBits getSampleCount() const {
    if (colorReady_) {
      return getAttachmentColor()->getSampleCount();
    }
    if (depthReady_) {
      return getAttachmentDepth()->getSampleCount();
    }
    return VK_SAMPLE_COUNT_1_BIT;
  }

  inline TextureVulkan *getAttachmentColor() const {
    return colorReady_ ? dynamic_cast<TextureVulkan *>(colorAttachment_.tex.get()) : nullptr;
  }

  inline TextureVulkan *getAttachmentDepth() const {
    return depthReady_ ? dynamic_cast<TextureVulkan *>(depthAttachment_.tex.get()) : nullptr;
  }

  void transitionLayoutBeginPass(VkCommandBuffer cmdBuffer);
  void transitionLayoutEndPass(VkCommandBuffer cmdBuffer);

  std::vector<VkSemaphore> getAttachmentsSemaphoresWait();
  std::vector<VkSemaphore> getAttachmentsSemaphoresSignal();

 private:
  bool createVkRenderPass(VkRenderPass &renderPass);
  bool createVkFramebuffer(FrameBufferContainerVK &fbo);
  RenderPassKeyVK makeRenderPassKey() const;
  FramebufferKeyVK makeFramebufferKey() const;

 private:
  UUID<FrameBufferVulkan> uuid_;
  VKContext &vkCtx_;
  VkDevice device_ = VK_NULL_HANDLE;

  uint32_t width_ = 0;
  uint32_t height_ = 0;

  ClearStates clearStates_{};
  VkRenderPass currRenderPass_ = VK_NULL_HANDLE;
  VkFramebuffer currFbo_ = VK_NULL_HANDLE;

  std::unordered_map<RenderPassKeyVK, VkRenderPass, RenderPassKeyVKHash> renderPassCache_;
  std::unordered_map<FramebufferKeyVK, FrameBufferContainerVK, FramebufferKeyVKHash> fboCache_;
};

}
