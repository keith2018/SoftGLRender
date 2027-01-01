/*
 * SoftGLRender
 * @author 	: keith@robot9.me
 *
 */

#pragma once

#include <cstdint>
#include <functional>
#include <vector>
#include "Base/UUID.h"
#include "EnumsVulkan.h"
#include "Render/Texture.h"
#include "VKContext.h"
#include "VKGLInterop.h"

namespace SoftGL {

class TextureVulkan : public Texture {
 public:
  TextureVulkan(VKContext &ctx, const TextureDesc &desc);
  ~TextureVulkan() override;

  inline int getId() const override { return uuid_.get(); }

  void setSamplerDesc(const SamplerDesc &sampler) override;
  void initImageData() override;
  void setImageData(const std::vector<std::shared_ptr<Buffer<RGBA>>> &buffers) override;
  void setImageData(const std::vector<std::shared_ptr<Buffer<float>>> &buffers) override;
  bool readPixels(uint32_t layer, uint32_t level, void *dst, size_t dstBytes) override;

  // Layout tracking & transitions
  VkImageLayout getLayout(uint32_t layer, uint32_t level) const;
  void setLayout(uint32_t layer, uint32_t level, VkImageLayout layout);
  void transitionLayout(VkCommandBuffer cmd, VkImageLayout newLayout,
                        uint32_t baseLayer, uint32_t layerCount,
                        uint32_t baseLevel, uint32_t levelCount);

  inline VkImageLayout getResolveLayout() const { return resolveLayout_; }
  inline void setResolveLayout(VkImageLayout layout) { resolveLayout_ = layout; }

  VkSampler &getSampler();
  VkImageView &getSampleImageView();
  VkImageView createResolveView();
  VkImageView createAttachmentView(VkImageAspectFlags aspect, uint32_t layer, uint32_t level);

  inline VkSampleCountFlagBits getSampleCount() const {
    return multiSample ? VK_SAMPLE_COUNT_4_BIT : VK_SAMPLE_COUNT_1_BIT;
  }
  inline VkImage getVkImage() const { return image_.image; }
  inline uint32_t getLevelCount() const { return levelCount_; }
  inline uint32_t getLayerCount() const { return layerCount_; }
  inline VkImageAspectFlags getImageAspect() const { return imageAspect_; }
  inline VKGLInterop &getGLInterop() { return glInterop_; }

  VkSemaphore getSemaphoreWait() {
    return needGLInterop_ ? glInterop_.consumeSemaphoreWait() : VK_NULL_HANDLE;
  }
  VkSemaphore getSemaphoreSignal() {
    return needGLInterop_ ? glInterop_.markSemaphoreSignal() : VK_NULL_HANDLE;
  }

  static void recordImageBarrier(VkCommandBuffer cmd, VkImage image,
                                 VkImageSubresourceRange subresourceRange,
                                 VkImageLayout oldLayout, VkImageLayout newLayout);

 private:
  VkImageCreateInfo makeImageCreateInfo(const void *pNext) const;
  VkImageCreateInfo makeResolveImageCreateInfo(const void *pNext) const;
  void createImageView(VkImageView &view, VkImage image) const;
  void generateMipmapsCmd(VkCommandBuffer cmd);
  void setImageDataInternal(const std::vector<const void *> &buffers, VkDeviceSize imageSize);

 private:
  UUID<TextureVulkan> uuid_;
  VKContext &vkCtx_;
  VkDevice device_ = VK_NULL_HANDLE;

  SamplerDesc samplerDesc_;
  bool needResolve_ = false;
  bool needMipmaps_ = false;

  uint32_t layerCount_ = 1;
  uint32_t levelCount_ = 1;
  VkImageAspectFlags imageAspect_ = VK_IMAGE_ASPECT_COLOR_BIT;
  VkFormat vkFormat_ = VK_FORMAT_MAX_ENUM;

  AllocatedImage image_{};
  AllocatedImage imageResolve_{};
  std::vector<VkImageLayout> layouts_;
  VkImageLayout resolveLayout_ = VK_IMAGE_LAYOUT_UNDEFINED;

  VkSampler sampler_ = VK_NULL_HANDLE;
  VkImageView sampleView_ = VK_NULL_HANDLE;

  bool needGLInterop_ = false;
  VKGLInterop glInterop_;
};

}
