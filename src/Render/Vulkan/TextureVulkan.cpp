/*
 * SoftGLRender
 * @author 	: keith@robot9.me
 *
 */

#include <cstdint>
#include "TextureVulkan.h"
#include <cmath>
#include <cstring>

namespace SoftGL {

namespace {

void getBarrierStagesAndAccess(VkImageLayout layout,
                               VkPipelineStageFlags &stage,
                               VkAccessFlags &access) {
  switch (layout) {
    case VK_IMAGE_LAYOUT_UNDEFINED:
      stage = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
      access = 0;
      break;
    case VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL:
      stage = VK_PIPELINE_STAGE_TRANSFER_BIT;
      access = VK_ACCESS_TRANSFER_WRITE_BIT;
      break;
    case VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL:
      stage = VK_PIPELINE_STAGE_TRANSFER_BIT;
      access = VK_ACCESS_TRANSFER_READ_BIT;
      break;
    case VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL:
      stage = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
      access = VK_ACCESS_SHADER_READ_BIT;
      break;
    case VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL:
      stage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
      access = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
      break;
    case VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL:
      stage = VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
      access = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
      break;
    default:
      stage = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
      access = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
      break;
  }
}

}  // namespace

TextureVulkan::TextureVulkan(VKContext &ctx, const TextureDesc &desc) : vkCtx_(ctx), glInterop_(ctx) {
  device_ = ctx.device();

  width = desc.width;
  height = desc.height;
  type = desc.type;
  format = desc.format;
  usage = desc.usage;
  useMipmaps = desc.useMipmaps;
  multiSample = desc.multiSample;
  tag = desc.tag;

  vkFormat_ = VK::cvtImageFormat(format, usage);
  needResolve_ = multiSample && (usage & TextureUsage_AttachmentColor);
  needMipmaps_ = useMipmaps && vkCtx_.linearBlitAvailable(vkFormat_);
  layerCount_ = (type == TextureType_CUBE) ? 6 : 1;
  levelCount_ = needMipmaps_ ? (static_cast<uint32_t>(std::floor(std::log2(std::max(width, height)))) + 1) : 1;
  imageAspect_ = (usage & TextureUsage_AttachmentDepth) ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT;

  layouts_.assign(static_cast<size_t>(layerCount_) * levelCount_, VK_IMAGE_LAYOUT_UNDEFINED);

  const void *imageCreatePNext = nullptr;
  const void *memoryCreatePNext = nullptr;
  if (usage & TextureUsage_RendererOutput) {
    needGLInterop_ = VKGLInterop::isAvailable();
    if (needGLInterop_) {
      glInterop_.createSharedSemaphores();
      imageCreatePNext = VKGLInterop::getExtImageCreateInfo();
      memoryCreatePNext = VKGLInterop::getExtMemoryAllocateInfo();
    }
  }

  if (needResolve_) {
    // MSAA image: use VMA (prefer lazily allocated memory when not sampled)
    bool transient = !(usage & TextureUsage_Sampler);
    vkCtx_.createImageVMA(image_, makeImageCreateInfo(nullptr), transient);

    // Resolve image: VMA for normal textures, dedicated external memory for VK-GL interop
    VkImageCreateInfo resolveInfo = makeResolveImageCreateInfo(imageCreatePNext);
    if (needGLInterop_) {
      vkCtx_.createImageDedicated(imageResolve_, resolveInfo, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, memoryCreatePNext);
      glInterop_.createSharedMemory(imageResolve_.memory, imageResolve_.allocationSize, true);
    } else {
      vkCtx_.createImageVMA(imageResolve_, resolveInfo, false);
    }
  } else {
    VkImageCreateInfo imgInfo = makeImageCreateInfo(imageCreatePNext);
    if (needGLInterop_) {
      vkCtx_.createImageDedicated(image_, imgInfo, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, memoryCreatePNext);
      glInterop_.createSharedMemory(image_.memory, image_.allocationSize, true);
    } else {
      vkCtx_.createImageVMA(image_, imgInfo, false);
    }
  }
}

TextureVulkan::~TextureVulkan() {
  // Release GL-VK interop handles & GL objects before freeing underlying Vulkan memory
  glInterop_.destroy();

  if (sampler_ != VK_NULL_HANDLE) {
    vkDestroySampler(device_, sampler_, nullptr);
    sampler_ = VK_NULL_HANDLE;
  }
  if (sampleView_ != VK_NULL_HANDLE) {
    vkDestroyImageView(device_, sampleView_, nullptr);
    sampleView_ = VK_NULL_HANDLE;
  }

  image_.destroy(device_, vkCtx_.allocator());
  imageResolve_.destroy(device_, vkCtx_.allocator());
}

void TextureVulkan::setSamplerDesc(const SamplerDesc &sampler) {
  if (samplerDesc_ != sampler) {
    samplerDesc_ = sampler;
    if (sampler_ != VK_NULL_HANDLE) {
      vkDestroySampler(device_, sampler_, nullptr);
      sampler_ = VK_NULL_HANDLE;
    }
  }
}

void TextureVulkan::initImageData() {
  if (usage & TextureUsage_Sampler) {
    vkCtx_.submitImmediate([&](VkCommandBuffer cmd) {
      transitionLayout(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, 0, layerCount_, 0, levelCount_);
    });
  }
}

VkImageLayout TextureVulkan::getLayout(uint32_t layer, uint32_t level) const {
  return layouts_[static_cast<size_t>(layer) * levelCount_ + level];
}

void TextureVulkan::setLayout(uint32_t layer, uint32_t level, VkImageLayout layout) {
  layouts_[static_cast<size_t>(layer) * levelCount_ + level] = layout;
}

void TextureVulkan::transitionLayout(VkCommandBuffer cmd, VkImageLayout newLayout,
                                     uint32_t baseLayer, uint32_t layerCount,
                                     uint32_t baseLevel, uint32_t levelCount) {
  // Fast path: check if all subresources in range share the same current layout
  VkImageLayout firstLayout = getLayout(baseLayer, baseLevel);
  bool uniform = true;
  for (uint32_t l = baseLayer; l < baseLayer + layerCount && uniform; l++) {
    for (uint32_t m = baseLevel; m < baseLevel + levelCount; m++) {
      if (getLayout(l, m) != firstLayout) {
        uniform = false;
        break;
      }
    }
  }

  if (uniform) {
    if (firstLayout == newLayout) {
      return;
    }
    VkImageSubresourceRange subRange{imageAspect_, baseLevel, levelCount, baseLayer, layerCount};
    recordImageBarrier(cmd, image_.image, subRange, firstLayout, newLayout);
    for (uint32_t l = baseLayer; l < baseLayer + layerCount; l++) {
      for (uint32_t m = baseLevel; m < baseLevel + levelCount; m++) {
        setLayout(l, m, newLayout);
      }
    }
    return;
  }

  for (uint32_t l = baseLayer; l < baseLayer + layerCount; l++) {
    for (uint32_t m = baseLevel; m < baseLevel + levelCount; m++) {
      VkImageLayout oldLayout = getLayout(l, m);
      if (oldLayout == newLayout) {
        continue;
      }
      VkImageSubresourceRange subRange{imageAspect_, m, 1, l, 1};
      recordImageBarrier(cmd, image_.image, subRange, oldLayout, newLayout);
      setLayout(l, m, newLayout);
    }
  }
}

void TextureVulkan::recordImageBarrier(VkCommandBuffer cmd, VkImage image,
                                       VkImageSubresourceRange subresourceRange,
                                       VkImageLayout oldLayout, VkImageLayout newLayout) {
  VkPipelineStageFlags srcStage = 0, dstStage = 0;
  VkAccessFlags srcAccess = 0, dstAccess = 0;
  getBarrierStagesAndAccess(oldLayout, srcStage, srcAccess);
  getBarrierStagesAndAccess(newLayout, dstStage, dstAccess);

  VkImageMemoryBarrier barrier{};
  barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
  barrier.oldLayout = oldLayout;
  barrier.newLayout = newLayout;
  barrier.srcAccessMask = srcAccess;
  barrier.dstAccessMask = dstAccess;
  barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  barrier.image = image;
  barrier.subresourceRange = subresourceRange;

  vkCmdPipelineBarrier(cmd, srcStage, dstStage, 0, 0, nullptr, 0, nullptr, 1, &barrier);
}

VkSampler &TextureVulkan::getSampler() {
  if (sampler_ != VK_NULL_HANDLE) {
    return sampler_;
  }

  VkSamplerCreateInfo samplerInfo{};
  samplerInfo.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
  samplerInfo.magFilter = VK::cvtFilter(samplerDesc_.filterMag);
  samplerInfo.minFilter = VK::cvtFilter(samplerDesc_.filterMin);
  samplerInfo.addressModeU = VK::cvtWrapMode(samplerDesc_.wrapS);
  samplerInfo.addressModeV = VK::cvtWrapMode(samplerDesc_.wrapT);
  samplerInfo.addressModeW = VK::cvtWrapMode(samplerDesc_.wrapR);
  samplerInfo.anisotropyEnable = VK_FALSE;
  samplerInfo.maxAnisotropy = 1.0f;
  samplerInfo.borderColor = VK::cvtBorderColor(samplerDesc_.borderColor);
  samplerInfo.unnormalizedCoordinates = VK_FALSE;
  samplerInfo.compareEnable = VK_FALSE;
  samplerInfo.compareOp = VK_COMPARE_OP_ALWAYS;
  samplerInfo.mipmapMode = VK::cvtMipmapMode(samplerDesc_.filterMin);
  samplerInfo.minLod = 0.0f;
  samplerInfo.maxLod = static_cast<float>(levelCount_);
  samplerInfo.mipLodBias = 0.0f;
  VK_CHECK(vkCreateSampler(device_, &samplerInfo, nullptr, &sampler_));

  return sampler_;
}

VkImageView &TextureVulkan::getSampleImageView() {
  if (sampleView_ == VK_NULL_HANDLE) {
    createImageView(sampleView_, needResolve_ ? imageResolve_.image : image_.image);
  }
  return sampleView_;
}

bool TextureVulkan::readPixels(uint32_t layer, uint32_t level, void *dst, size_t dstBytes) {
  if (!dst) {
    return false;
  }
  if (multiSample && !needResolve_) {
    return false;
  }

  uint32_t srcLayer = needResolve_ ? 0 : layer;
  uint32_t srcLevel = needResolve_ ? 0 : level;
  if (srcLayer >= layerCount_ || srcLevel >= levelCount_) {
    return false;
  }

  uint32_t w = getLevelWidth(srcLevel);
  uint32_t h = getLevelHeight(srcLevel);
  VkDeviceSize bufferSize = static_cast<VkDeviceSize>(w) * h * getPixelByteSize();
  if (dstBytes < static_cast<size_t>(bufferSize)) {
    return false;
  }

  VkImage srcImage = needResolve_ ? imageResolve_.image : image_.image;
  VkImageLayout origLayout = needResolve_ ? resolveLayout_ : getLayout(srcLayer, srcLevel);
  if (origLayout == VK_IMAGE_LAYOUT_UNDEFINED) {
    return false;
  }

  AllocatedBuffer readback{};
  vkCtx_.createReadbackBuffer(readback, bufferSize);

  VkImageSubresourceRange subRange{imageAspect_, srcLevel, 1, srcLayer, 1};
  vkCtx_.submitImmediate([&](VkCommandBuffer cmd) {
    recordImageBarrier(cmd, srcImage, subRange, origLayout, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);

    VkBufferImageCopy copyRegion{};
    copyRegion.imageSubresource.aspectMask = imageAspect_;
    copyRegion.imageSubresource.mipLevel = srcLevel;
    copyRegion.imageSubresource.baseArrayLayer = srcLayer;
    copyRegion.imageSubresource.layerCount = 1;
    copyRegion.imageExtent = {w, h, 1};

    vkCmdCopyImageToBuffer(cmd, srcImage, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, readback.buffer, 1, &copyRegion);
    recordImageBarrier(cmd, srcImage, subRange, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, origLayout);
  });

  vmaInvalidateAllocation(vkCtx_.allocator(), readback.allocation, 0, bufferSize);
  std::memcpy(dst, readback.allocInfo.pMappedData, static_cast<size_t>(bufferSize));
  readback.destroy(vkCtx_.allocator());
  return true;
}

VkImageCreateInfo TextureVulkan::makeImageCreateInfo(const void *pNext) const {
  VkImageCreateInfo imageInfo{};
  imageInfo.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
  imageInfo.pNext = pNext;
  imageInfo.imageType = VK::cvtImageType(type);
  imageInfo.format = vkFormat_;
  imageInfo.extent = {static_cast<uint32_t>(width), static_cast<uint32_t>(height), 1};
  imageInfo.mipLevels = levelCount_;
  imageInfo.arrayLayers = layerCount_;
  imageInfo.samples = getSampleCount();
  imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
  imageInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
  imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;

  if (type == TextureType_CUBE) {
    imageInfo.flags |= VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT;
  }
  if (usage & TextureUsage_Sampler) {
    imageInfo.usage |= VK_IMAGE_USAGE_SAMPLED_BIT;
  }
  if (usage & TextureUsage_UploadData) {
    imageInfo.usage |= VK_IMAGE_USAGE_TRANSFER_DST_BIT;
  }
  if (usage & TextureUsage_AttachmentColor) {
    imageInfo.usage |= VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
  }
  if (usage & TextureUsage_AttachmentDepth) {
    imageInfo.usage |= VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
  }
  if (needResolve_) {
    // Only mark transient if not also used as a sampled texture (VUID-VkImageCreateInfo-usage-00963)
    if (!(usage & TextureUsage_Sampler)) {
      imageInfo.usage |= VK_IMAGE_USAGE_TRANSIENT_ATTACHMENT_BIT;
    }
  } else {
    imageInfo.usage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
  }
  return imageInfo;
}

VkImageCreateInfo TextureVulkan::makeResolveImageCreateInfo(const void *pNext) const {
  VkImageCreateInfo imageInfo{};
  imageInfo.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
  imageInfo.pNext = pNext;
  imageInfo.imageType = VK::cvtImageType(type);
  imageInfo.format = vkFormat_;
  imageInfo.extent = {static_cast<uint32_t>(width), static_cast<uint32_t>(height), 1};
  imageInfo.mipLevels = 1;
  imageInfo.arrayLayers = 1;
  imageInfo.samples = VK_SAMPLE_COUNT_1_BIT;
  imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
  imageInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
  imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  imageInfo.usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
  if (usage & TextureUsage_Sampler) {
    imageInfo.usage |= VK_IMAGE_USAGE_SAMPLED_BIT;
  }
  return imageInfo;
}

void TextureVulkan::createImageView(VkImageView &view, VkImage image) const {
  VkImageViewCreateInfo viewInfo{};
  viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
  viewInfo.viewType = VK::cvtImageViewType(type);
  viewInfo.format = vkFormat_;
  viewInfo.subresourceRange = {imageAspect_, 0, levelCount_, 0, layerCount_};
  viewInfo.image = image;
  VK_CHECK(vkCreateImageView(device_, &viewInfo, nullptr, &view));
}

VkImageView TextureVulkan::createResolveView() {
  VkImageView view = VK_NULL_HANDLE;
  createImageView(view, imageResolve_.image);
  return view;
}

VkImageView TextureVulkan::createAttachmentView(VkImageAspectFlags aspect, uint32_t layer, uint32_t level) {
  VkImageView view = VK_NULL_HANDLE;
  VkImageViewCreateInfo viewInfo{};
  viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
  viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
  viewInfo.format = vkFormat_;
  viewInfo.subresourceRange = {aspect, level, 1, layer, 1};
  viewInfo.image = image_.image;
  VK_CHECK(vkCreateImageView(device_, &viewInfo, nullptr, &view));
  return view;
}

void TextureVulkan::generateMipmapsCmd(VkCommandBuffer cmd) {
  for (uint32_t layer = 0; layer < layerCount_; layer++) {
    for (uint32_t level = 1; level < levelCount_; level++) {
      VkImageSubresourceRange srcRange{imageAspect_, level - 1, 1, layer, 1};
      recordImageBarrier(cmd, image_.image, srcRange,
                         VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);

      VkImageBlit blit{};
      blit.srcOffsets[1] = {static_cast<int32_t>(getLevelWidth(level - 1)),
                            static_cast<int32_t>(getLevelHeight(level - 1)), 1};
      blit.srcSubresource = {imageAspect_, level - 1, layer, 1};
      blit.dstOffsets[1] = {static_cast<int32_t>(getLevelWidth(level)),
                            static_cast<int32_t>(getLevelHeight(level)), 1};
      blit.dstSubresource = {imageAspect_, level, layer, 1};

      vkCmdBlitImage(cmd,
                     image_.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                     image_.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                     1, &blit, VK_FILTER_LINEAR);

      recordImageBarrier(cmd, image_.image, srcRange,
                         VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
      setLayout(layer, level - 1, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    }

    VkImageSubresourceRange lastRange{imageAspect_, levelCount_ - 1, 1, layer, 1};
    recordImageBarrier(cmd, image_.image, lastRange,
                       VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    setLayout(layer, levelCount_ - 1, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
  }
}

void TextureVulkan::setImageData(const std::vector<std::shared_ptr<Buffer<RGBA>>> &buffers) {
  if (format != TextureFormat_RGBA8 || buffers.size() != layerCount_ || !buffers[0]) {
    LOGE("TextureVulkan::setImageData(RGBA) invalid arguments");
    return;
  }
  if (buffers[0]->getRawDataSize() != static_cast<size_t>(width) * height) {
    LOGE("TextureVulkan::setImageData error: size not match");
    return;
  }

  std::vector<const void *> ptrs;
  ptrs.reserve(buffers.size());
  for (const auto &buff : buffers) {
    ptrs.push_back(buff->getRawDataPtr());
  }
  setImageDataInternal(ptrs, buffers[0]->getRawDataBytesSize());
}

void TextureVulkan::setImageData(const std::vector<std::shared_ptr<Buffer<float>>> &buffers) {
  if (format != TextureFormat_FLOAT32 || buffers.size() != layerCount_ || !buffers[0]) {
    LOGE("TextureVulkan::setImageData(float) invalid arguments");
    return;
  }
  if (buffers[0]->getRawDataSize() != static_cast<size_t>(width) * height) {
    LOGE("TextureVulkan::setImageData error: size not match");
    return;
  }

  std::vector<const void *> ptrs;
  ptrs.reserve(buffers.size());
  for (const auto &buff : buffers) {
    ptrs.push_back(buff->getRawDataPtr());
  }
  setImageDataInternal(ptrs, buffers[0]->getRawDataBytesSize());
}

void TextureVulkan::setImageDataInternal(const std::vector<const void *> &buffers, VkDeviceSize imageSize) {
  VkDeviceSize totalSize = imageSize * layerCount_;
  AllocatedBuffer staging{};
  vkCtx_.createStagingBuffer(staging, totalSize);

  auto *dataPtr = static_cast<uint8_t *>(staging.allocInfo.pMappedData);
  for (const auto *ptr : buffers) {
    std::memcpy(dataPtr, ptr, static_cast<size_t>(imageSize));
    dataPtr += imageSize;
  }
  vmaFlushAllocation(vkCtx_.allocator(), staging.allocation, 0, totalSize);

  std::vector<VkBufferImageCopy> copyRegions(layerCount_);
  for (uint32_t layer = 0; layer < layerCount_; layer++) {
    copyRegions[layer].bufferOffset = layer * imageSize;
    copyRegions[layer].imageSubresource = {imageAspect_, 0, layer, 1};
    copyRegions[layer].imageExtent = {static_cast<uint32_t>(width), static_cast<uint32_t>(height), 1};
  }

  vkCtx_.submitImmediate([&](VkCommandBuffer cmd) {
    transitionLayout(cmd, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0, layerCount_, 0, levelCount_);
    vkCmdCopyBufferToImage(cmd, staging.buffer, image_.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                           static_cast<uint32_t>(copyRegions.size()), copyRegions.data());
    if (needMipmaps_) {
      generateMipmapsCmd(cmd);
    } else {
      transitionLayout(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, 0, layerCount_, 0, levelCount_);
    }
  });

  staging.destroy(vkCtx_.allocator());
}

}
