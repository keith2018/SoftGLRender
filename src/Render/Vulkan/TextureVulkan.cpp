/*
 * SoftGLRender
 * @author 	: keith@robot9.me
 *
 */

#include "TextureVulkan.h"
#include "Base/Timer.h"

namespace SoftGL {

TextureVulkan::TextureVulkan(VKContext &ctx, const TextureDesc &desc) : vkCtx_(ctx), glInterop_({ctx}) {
  device_ = ctx.device();

  width = desc.width;
  height = desc.height;
  type = desc.type;
  format = desc.format;
  usage = desc.usage;
  useMipmaps = desc.useMipmaps;
  multiSample = desc.multiSample;

  // image format
  vkFormat_ = VK::cvtImageFormat(format, usage);

  // only multi sample color attachment need to be resolved
  needResolve_ = multiSample && (usage & TextureUsage_AttachmentColor);
  needMipmaps_ = useMipmaps && vkCtx_.linearBlitAvailable(vkFormat_);
  layerCount_ = getLayerCount();
  if (needMipmaps_) {
    levelCount_ = static_cast<uint32_t>(std::floor(std::log2(std::max(width, height)))) + 1;
  } else {
    levelCount_ = 1;
  }
  imageAspect_ = getImageAspect();

  // OpenGL interop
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
    createImage();
    // try lazy allocation (common on mobile TBDR GPUs; silently fall back on desktop GPUs)
    bool memoryReady = vkCtx_.createImageMemory(
        image_, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT | VK_MEMORY_PROPERTY_LAZILY_ALLOCATED_BIT,
        nullptr, false, false);
    if (!memoryReady) {
      vkCtx_.createImageMemory(image_, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    }

    // resolve
    createImageResolve(imageCreatePNext);
    vkCtx_.createImageMemory(imageResolve_, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
                             memoryCreatePNext, true, needGLInterop_);

    if (needGLInterop_) {
      glInterop_.createSharedMemory(imageResolve_.memory, imageResolve_.allocationSize, true);
    }
  } else {
    createImage(imageCreatePNext);
    vkCtx_.createImageMemory(image_, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
                             memoryCreatePNext, true, needGLInterop_);

    if (needGLInterop_) {
      glInterop_.createSharedMemory(image_.memory, image_.allocationSize, true);
    }
  }
}

TextureVulkan::~TextureVulkan() {
  vkDestroySampler(device_, sampler_, nullptr);
  vkDestroyImageView(device_, sampleView_, nullptr);

  image_.destroy(device_);
  imageResolve_.destroy(device_);

  readbackBuffer_.destroy(vkCtx_.allocator());
  uploadStagingBuffer_.destroy(vkCtx_.allocator());
}

void TextureVulkan::initImageData() {
  if (usage & TextureUsage_Sampler) {
    auto *cmd = vkCtx_.beginCommands();

    VkImageSubresourceRange subRange{};
    subRange.aspectMask = imageAspect_;
    subRange.baseMipLevel = 0;
    subRange.baseArrayLayer = 0;
    subRange.levelCount = levelCount_;
    subRange.layerCount = layerCount_;

    transitionImageLayout(cmd->cmdBuffer, image_.image, subRange,
                          0,
                          VK_ACCESS_SHADER_READ_BIT,
                          VK_IMAGE_LAYOUT_UNDEFINED,
                          VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                          VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                          VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);

    vkCtx_.endCommands(cmd);
  }
}

void TextureVulkan::dumpImage(const char *path, uint32_t layer, uint32_t level) {
  if (multiSample) {
    return;
  }

  readPixels(layer, level, [&](uint8_t *buffer, uint32_t w, uint32_t h, uint32_t rowStride) -> void {
    auto *pixels = new uint8_t[w * h * 4];
    uint32_t rowBytes = w * getPixelByteSize();
    for (uint32_t i = 0; i < h; i++) {
      memcpy(pixels + i * rowBytes, buffer + i * rowStride, rowBytes);
    }

    // convert float to rgba
    if (format == TextureFormat_FLOAT32) {
      ImageUtils::convertFloatImage(reinterpret_cast<RGBA *>(pixels), reinterpret_cast<float *>(pixels), w, h);
    }
    ImageUtils::writeImage(path, (int) w, (int) h, 4, pixels, (int) w * 4, true);
    delete[] pixels;
  });
}

// TODO enable cache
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
  samplerInfo.maxAnisotropy = vkCtx_.getPhysicalDeviceProperties().limits.maxSamplerAnisotropy;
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

void TextureVulkan::readPixels(uint32_t layer, uint32_t level,
                               const std::function<void(uint8_t *buffer, uint32_t width, uint32_t height, uint32_t rowStride)> &func) {
  uint32_t srcLayer = needResolve_ ? 0 : layer;
  uint32_t srcLevel = needResolve_ ? 0 : level;
  uint32_t w = getLevelWidth(srcLevel);
  uint32_t h = getLevelHeight(srcLevel);
  uint32_t rowStride = w * getPixelByteSize();
  VkDeviceSize bufferSize = static_cast<VkDeviceSize>(rowStride) * h;

  if (readbackBuffer_.buffer == VK_NULL_HANDLE || readbackBufferSize_ < bufferSize) {
    readbackBuffer_.destroy(vkCtx_.allocator());
    vkCtx_.createReadbackBuffer(readbackBuffer_, bufferSize);
    readbackBufferSize_ = bufferSize;
  }

  VkImage srcImage = needResolve_ ? imageResolve_.image : image_.image;

  // Determine the image's current layout & stage based on its usage
  VkImageLayout origLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
  VkAccessFlags origAccess = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
  VkPipelineStageFlags origStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;

  if (needResolve_) {
    origLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    origAccess = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    origStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
  } else if (usage & TextureUsage_AttachmentDepth) {
    if (usage & TextureUsage_Sampler) {
      origLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
      origAccess = VK_ACCESS_SHADER_READ_BIT;
      origStage = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
    } else {
      origLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
      origAccess = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
      origStage = VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
    }
  } else if ((usage & TextureUsage_Sampler) && !(usage & TextureUsage_RendererOutput)) {
    origLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    origAccess = VK_ACCESS_SHADER_READ_BIT;
    origStage = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
  }

  auto *copyCmd = vkCtx_.beginCommands();

  VkImageSubresourceRange subRange{};
  subRange.aspectMask = imageAspect_;
  subRange.baseMipLevel = srcLevel;
  subRange.baseArrayLayer = srcLayer;
  subRange.levelCount = 1;
  subRange.layerCount = 1;

  transitionImageLayout(copyCmd->cmdBuffer, srcImage, subRange,
                        origAccess,
                        VK_ACCESS_TRANSFER_READ_BIT,
                        origLayout,
                        VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                        origStage,
                        VK_PIPELINE_STAGE_TRANSFER_BIT);

  VkBufferImageCopy copyRegion{};
  copyRegion.bufferOffset = 0;
  copyRegion.bufferRowLength = 0;
  copyRegion.bufferImageHeight = 0;
  copyRegion.imageSubresource.aspectMask = imageAspect_;
  copyRegion.imageSubresource.mipLevel = srcLevel;
  copyRegion.imageSubresource.baseArrayLayer = srcLayer;
  copyRegion.imageSubresource.layerCount = 1;
  copyRegion.imageOffset = {0, 0, 0};
  copyRegion.imageExtent = {w, h, 1};

  vkCmdCopyImageToBuffer(copyCmd->cmdBuffer,
                         srcImage,
                         VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                         readbackBuffer_.buffer,
                         1,
                         &copyRegion);

  transitionImageLayout(copyCmd->cmdBuffer, srcImage, subRange,
                        VK_ACCESS_TRANSFER_READ_BIT,
                        origAccess,
                        VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                        origLayout,
                        VK_PIPELINE_STAGE_TRANSFER_BIT,
                        origStage);

  vkCtx_.endCommands(copyCmd);
  vkCtx_.waitCommands(copyCmd);

  vmaInvalidateAllocation(vkCtx_.allocator(), readbackBuffer_.allocation, 0, bufferSize);

  if (func) {
    func(reinterpret_cast<uint8_t *>(readbackBuffer_.allocInfo.pMappedData), w, h, rowStride);
  }
}

void TextureVulkan::createImage(const void *pNext) {
  if (image_.image != VK_NULL_HANDLE) {
    return;
  }

  VkImageCreateInfo imageInfo{};
  imageInfo.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
  imageInfo.pNext = pNext;
  imageInfo.flags = 0;
  imageInfo.imageType = VK::cvtImageType(type);
  imageInfo.format = vkFormat_;
  imageInfo.extent.width = width;
  imageInfo.extent.height = height;
  imageInfo.extent.depth = 1;
  imageInfo.mipLevels = levelCount_;
  imageInfo.arrayLayers = layerCount_;
  imageInfo.samples = getSampleCount();
  imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
  imageInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
  imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  imageInfo.usage = 0;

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
    imageInfo.usage |= VK_IMAGE_USAGE_TRANSIENT_ATTACHMENT_BIT;
  } else {
    imageInfo.usage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
  }

  VK_CHECK(vkCreateImage(device_, &imageInfo, nullptr, &image_.image));
}

void TextureVulkan::createImageResolve(const void *pNext) {
  if (imageResolve_.image != VK_NULL_HANDLE) {
    return;
  }

  VkImageCreateInfo imageInfo{};
  imageInfo.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
  imageInfo.pNext = pNext;
  imageInfo.imageType = VK::cvtImageType(type);
  imageInfo.format = vkFormat_;
  imageInfo.extent.width = width;
  imageInfo.extent.height = height;
  imageInfo.extent.depth = 1;
  imageInfo.mipLevels = 1;
  imageInfo.arrayLayers = 1;
  imageInfo.samples = VK_SAMPLE_COUNT_1_BIT;
  imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
  imageInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
  imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  imageInfo.usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT;

  if (usage & TextureUsage_Sampler) {
    imageInfo.usage |= VK_IMAGE_USAGE_SAMPLED_BIT;
  }
  if (usage & TextureUsage_AttachmentColor) {
    imageInfo.usage |= VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
  }

  VK_CHECK(vkCreateImage(device_, &imageInfo, nullptr, &imageResolve_.image));
}

void TextureVulkan::createImageView(VkImageView &view, VkImage &image) {
  VkImageViewCreateInfo imageViewCreateInfo{};
  imageViewCreateInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
  imageViewCreateInfo.viewType = VK::cvtImageViewType(type);
  imageViewCreateInfo.format = vkFormat_;
  imageViewCreateInfo.subresourceRange = {};
  imageViewCreateInfo.subresourceRange.aspectMask = imageAspect_;
  imageViewCreateInfo.subresourceRange.baseMipLevel = 0;
  imageViewCreateInfo.subresourceRange.levelCount = levelCount_;
  imageViewCreateInfo.subresourceRange.baseArrayLayer = 0;
  imageViewCreateInfo.subresourceRange.layerCount = layerCount_;
  imageViewCreateInfo.image = image;
  VK_CHECK(vkCreateImageView(device_, &imageViewCreateInfo, nullptr, &view));
}

VkImageView TextureVulkan::createResolveView() {
  VkImageView view{};
  createImageView(view, imageResolve_.image);
  return view;
}

VkImageView TextureVulkan::createAttachmentView(VkImageAspectFlags aspect, uint32_t layer, uint32_t level) {
  VkImageView view{};
  VkImageViewCreateInfo imageViewCreateInfo{};
  imageViewCreateInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
  imageViewCreateInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;  // force view type 2D
  imageViewCreateInfo.format = vkFormat_;
  imageViewCreateInfo.subresourceRange = {};
  imageViewCreateInfo.subresourceRange.aspectMask = aspect;
  imageViewCreateInfo.subresourceRange.baseMipLevel = level;
  imageViewCreateInfo.subresourceRange.levelCount = 1;
  imageViewCreateInfo.subresourceRange.baseArrayLayer = layer;
  imageViewCreateInfo.subresourceRange.layerCount = 1;
  imageViewCreateInfo.image = image_.image;
  VK_CHECK(vkCreateImageView(device_, &imageViewCreateInfo, nullptr, &view));
  return view;
}

void TextureVulkan::generateMipmaps() {
  auto *cmd = vkCtx_.beginCommands();

  VkImageSubresourceRange subRange{};
  subRange.aspectMask = imageAspect_;
  subRange.baseMipLevel = 0;
  subRange.baseArrayLayer = 0;
  subRange.levelCount = 1;
  subRange.layerCount = 1;

  for (uint32_t layer = 0; layer < layerCount_; layer++) {
    subRange.baseArrayLayer = layer;

    for (uint32_t level = 1; level < levelCount_; level++) {
      // set src level layout to transfer read
      subRange.baseMipLevel = level - 1;
      transitionImageLayout(cmd->cmdBuffer, image_.image, subRange,
                            VK_ACCESS_TRANSFER_WRITE_BIT,
                            VK_ACCESS_TRANSFER_READ_BIT,
                            VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                            VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                            VK_PIPELINE_STAGE_TRANSFER_BIT,
                            VK_PIPELINE_STAGE_TRANSFER_BIT);

      VkImageBlit blit{};
      blit.srcOffsets[0] = {0, 0, 0};
      blit.srcOffsets[1] = {(int32_t) getLevelWidth(level - 1), (int32_t) getLevelHeight(level - 1), 1};
      blit.srcSubresource.aspectMask = imageAspect_;
      blit.srcSubresource.mipLevel = level - 1;
      blit.srcSubresource.baseArrayLayer = layer;
      blit.srcSubresource.layerCount = 1;
      blit.dstOffsets[0] = {0, 0, 0};
      blit.dstOffsets[1] = {(int32_t) getLevelWidth(level), (int32_t) getLevelHeight(level), 1};
      blit.dstSubresource.aspectMask = imageAspect_;
      blit.dstSubresource.mipLevel = level;
      blit.dstSubresource.baseArrayLayer = layer;
      blit.dstSubresource.layerCount = 1;

      vkCmdBlitImage(cmd->cmdBuffer,
                     image_.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                     image_.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                     1, &blit,
                     VK_FILTER_LINEAR);

      // set src level layout to shader read
      transitionImageLayout(cmd->cmdBuffer, image_.image, subRange,
                            VK_ACCESS_TRANSFER_READ_BIT,
                            VK_ACCESS_SHADER_READ_BIT,
                            VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                            VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                            VK_PIPELINE_STAGE_TRANSFER_BIT,
                            VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
    }

    // set last level layout to shader read
    subRange.baseMipLevel = levelCount_ - 1;
    transitionImageLayout(cmd->cmdBuffer, image_.image, subRange,
                          VK_ACCESS_TRANSFER_WRITE_BIT,
                          VK_ACCESS_SHADER_READ_BIT,
                          VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                          VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                          VK_PIPELINE_STAGE_TRANSFER_BIT,
                          VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
  }

  vkCtx_.endCommands(cmd);
}

void TextureVulkan::setImageData(const std::vector<std::shared_ptr<Buffer<RGBA>>> &buffers) {
  if (format != TextureFormat_RGBA8) {
    LOGE("setImageData error: format not match");
    return;
  }

  if (buffers.size() != layerCount_) {
    LOGE("setImageData error: layer count not match");
    return;
  }

  auto &dataBuffer = buffers[0];
  if (dataBuffer->getRawDataSize() != width * height) {
    LOGE("setImageData error: size not match");
    return;
  }

  VkDeviceSize imageSize = dataBuffer->getRawDataBytesSize();
  std::vector<const void *> buffersPtr;
  buffersPtr.reserve(buffers.size());
  for (auto &buff : buffers) {
    buffersPtr.push_back(buff->getRawDataPtr());
  }

  setImageDataInternal(buffersPtr, imageSize);
}

void TextureVulkan::setImageData(const std::vector<std::shared_ptr<Buffer<float>>> &buffers) {
  if (format != TextureFormat_FLOAT32) {
    LOGE("setImageData error: format not match");
    return;
  }

  if (buffers.size() != layerCount_) {
    LOGE("setImageData error: layer count not match");
    return;
  }

  auto &dataBuffer = buffers[0];
  if (dataBuffer->getRawDataSize() != width * height) {
    LOGE("setImageData error: size not match");
    return;
  }

  VkDeviceSize imageSize = dataBuffer->getRawDataBytesSize();
  std::vector<const void *> buffersPtr;
  buffersPtr.reserve(buffers.size());
  for (auto &buff : buffers) {
    buffersPtr.push_back(buff->getRawDataPtr());
  }

  setImageDataInternal(buffersPtr, imageSize);
}

void TextureVulkan::setImageDataInternal(const std::vector<const void *> &buffers, VkDeviceSize imageSize) {
  VkDeviceSize bufferSize = imageSize * layerCount_;
  if (uploadStagingBuffer_.buffer == VK_NULL_HANDLE) {
    vkCtx_.createStagingBuffer(uploadStagingBuffer_, bufferSize);
  }

  auto *dataPtr = (uint8_t *) uploadStagingBuffer_.allocInfo.pMappedData;
  for (auto &ptr : buffers) {
    memcpy(dataPtr, ptr, static_cast<size_t>(imageSize));
    dataPtr += imageSize;
  }

  auto *copyCmd = vkCtx_.beginCommands();

  VkImageSubresourceRange subRange{};
  subRange.aspectMask = imageAspect_;
  subRange.baseMipLevel = 0;
  subRange.baseArrayLayer = 0;
  subRange.levelCount = levelCount_;
  subRange.layerCount = layerCount_;

  transitionImageLayout(copyCmd->cmdBuffer, image_.image, subRange,
                        0,
                        VK_ACCESS_TRANSFER_WRITE_BIT,
                        VK_IMAGE_LAYOUT_UNDEFINED,
                        VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                        VK_PIPELINE_STAGE_TRANSFER_BIT,
                        VK_PIPELINE_STAGE_TRANSFER_BIT);

  std::vector<VkBufferImageCopy> copyRegions;
  for (uint32_t layer = 0; layer < layerCount_; layer++) {
    VkBufferImageCopy region{};
    region.bufferOffset = layer * imageSize;
    region.imageSubresource.aspectMask = imageAspect_;
    region.imageSubresource.mipLevel = 0;
    region.imageSubresource.baseArrayLayer = layer;
    region.imageSubresource.layerCount = 1;
    region.imageOffset = {0, 0, 0};
    region.imageExtent = {(uint32_t) width, (uint32_t) height, 1};
    copyRegions.push_back(region);
  }

  vkCmdCopyBufferToImage(copyCmd->cmdBuffer,
                         uploadStagingBuffer_.buffer,
                         image_.image,
                         VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                         copyRegions.size(),
                         copyRegions.data());

  // transitioned to VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL while generating mipmaps
  if (!needMipmaps_) {
    transitionImageLayout(copyCmd->cmdBuffer, image_.image, subRange,
                          VK_ACCESS_TRANSFER_WRITE_BIT,
                          VK_ACCESS_SHADER_READ_BIT,
                          VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                          VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                          VK_PIPELINE_STAGE_TRANSFER_BIT,
                          VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
  }

  vkCtx_.endCommands(copyCmd);

  if (needMipmaps_) {
    generateMipmaps();
  }
}

void TextureVulkan::transitionImageLayout(VkCommandBuffer commandBuffer, VkImage image,
                                          VkImageSubresourceRange subresourceRange,
                                          VkAccessFlags srcMask,
                                          VkAccessFlags dstMask,
                                          VkImageLayout oldLayout,
                                          VkImageLayout newLayout,
                                          VkPipelineStageFlags srcStage,
                                          VkPipelineStageFlags dstStage) {
  VkImageMemoryBarrier barrier{};
  barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
  barrier.oldLayout = oldLayout;
  barrier.newLayout = newLayout;
  barrier.srcAccessMask = srcMask;
  barrier.dstAccessMask = dstMask;
  barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  barrier.image = image;
  barrier.subresourceRange = subresourceRange;

  vkCmdPipelineBarrier(commandBuffer, srcStage, dstStage, 0, 0, nullptr, 0, nullptr, 1, &barrier);
}

}
