/*
 * SoftGLRender
 * @author 	: keith@robot9.me
 *
 */

#pragma once

#include <cstdint>
#include <cstring>
#include "Base/UUID.h"
#include "Render/Vertex.h"
#include "VKContext.h"
#include "VulkanUtils.h"

namespace SoftGL {

class VertexArrayObjectVulkan : public VertexArrayObject {
 public:
  VertexArrayObjectVulkan(VKContext &ctx, const VertexArray &vertexArr) : vkCtx_(ctx) {
    if (!vertexArr.vertexesBuffer || !vertexArr.indexBuffer) {
      return;
    }

    vertexStride_ = vertexArr.vertexSize;
    vertexAttrs_ = vertexArr.vertexesDesc;
    vertexBufferSize_ = vertexArr.vertexesBufferLength;
    indicesCnt_ = static_cast<uint32_t>(vertexArr.indexBufferLength / sizeof(int32_t));

    bindingDescription_.binding = 0;
    bindingDescription_.stride = static_cast<uint32_t>(vertexArr.vertexSize);
    bindingDescription_.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;

    attributeDescriptions_.resize(vertexAttrs_.size());
    for (size_t i = 0; i < vertexAttrs_.size(); i++) {
      const auto &attr = vertexAttrs_[i];
      attributeDescriptions_[i].binding = 0;
      attributeDescriptions_[i].location = static_cast<uint32_t>(i);
      attributeDescriptions_[i].format = vertexAttributeFormat(attr.size);
      attributeDescriptions_[i].offset = static_cast<uint32_t>(attr.offset);
    }

    vertexInputInfo_.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    vertexInputInfo_.vertexBindingDescriptionCount = 1;
    vertexInputInfo_.pVertexBindingDescriptions = &bindingDescription_;
    vertexInputInfo_.vertexAttributeDescriptionCount = static_cast<uint32_t>(attributeDescriptions_.size());
    vertexInputInfo_.pVertexAttributeDescriptions = attributeDescriptions_.data();

    vkCtx_.createGPUBuffer(vertexBuffer_, vertexArr.vertexesBufferLength, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
    vkCtx_.createGPUBuffer(indexBuffer_, vertexArr.indexBufferLength, VK_BUFFER_USAGE_INDEX_BUFFER_BIT);

    uploadToGPUBuffer(vertexBuffer_, vertexArr.vertexesBuffer, vertexArr.vertexesBufferLength,
                      VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT);
    uploadToGPUBuffer(indexBuffer_, vertexArr.indexBuffer, vertexArr.indexBufferLength,
                      VK_ACCESS_INDEX_READ_BIT);
  }

  ~VertexArrayObjectVulkan() override {
    vertexBuffer_.destroy(vkCtx_.allocator());
    indexBuffer_.destroy(vkCtx_.allocator());
  }

  int getId() const override {
    return uuid_.get();
  }

  void updateVertexData(const void *data, size_t length) override {
    if (!data || length == 0 || vertexBuffer_.buffer == VK_NULL_HANDLE) {
      return;
    }
    size_t copySize = std::min(length, static_cast<size_t>(vertexBufferSize_));
    uploadToGPUBuffer(vertexBuffer_, data, copySize, VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT);
  }

  static VkFormat vertexAttributeFormat(size_t size) {
    switch (size) {
      case 1: return VK_FORMAT_R32_SFLOAT;
      case 2: return VK_FORMAT_R32G32_SFLOAT;
      case 3: return VK_FORMAT_R32G32B32_SFLOAT;
      case 4: return VK_FORMAT_R32G32B32A32_SFLOAT;
      default: return VK_FORMAT_UNDEFINED;
    }
  }

  inline const VkPipelineVertexInputStateCreateInfo &getVertexInputInfo() const { return vertexInputInfo_; }
  inline size_t getVertexStride() const { return vertexStride_; }
  inline const std::vector<VertexAttributeDesc> &getVertexAttrs() const { return vertexAttrs_; }
  inline uint32_t getIndicesCnt() const { return indicesCnt_; }
  inline VkBuffer getVertexBuffer() const { return vertexBuffer_.buffer; }
  inline VkBuffer getIndexBuffer() const { return indexBuffer_.buffer; }

 private:
  void uploadToGPUBuffer(const AllocatedBuffer &dstBuffer, const void *srcData,
                         VkDeviceSize size, VkAccessFlags dstAccessMask) {
    AllocatedBuffer staging{};
    vkCtx_.createStagingBuffer(staging, size);
    std::memcpy(staging.allocInfo.pMappedData, srcData, static_cast<size_t>(size));
    vmaFlushAllocation(vkCtx_.allocator(), staging.allocation, 0, size);

    vkCtx_.submitImmediate([&](VkCommandBuffer cmd) {
      VkBufferCopy copyRegion{};
      copyRegion.size = size;
      vkCmdCopyBuffer(cmd, staging.buffer, dstBuffer.buffer, 1, &copyRegion);

      VkBufferMemoryBarrier barrier{};
      barrier.sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER;
      barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
      barrier.dstAccessMask = dstAccessMask;
      barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
      barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
      barrier.buffer = dstBuffer.buffer;
      barrier.offset = 0;
      barrier.size = size;
      vkCmdPipelineBarrier(cmd,
                           VK_PIPELINE_STAGE_TRANSFER_BIT,
                           VK_PIPELINE_STAGE_VERTEX_INPUT_BIT,
                           0, 0, nullptr, 1, &barrier, 0, nullptr);
    });

    staging.destroy(vkCtx_.allocator());
  }

 private:
  UUID<VertexArrayObjectVulkan> uuid_;
  VKContext &vkCtx_;

  size_t vertexStride_ = 0;
  std::vector<VertexAttributeDesc> vertexAttrs_;
  VkDeviceSize vertexBufferSize_ = 0;
  uint32_t indicesCnt_ = 0;

  VkPipelineVertexInputStateCreateInfo vertexInputInfo_{};
  VkVertexInputBindingDescription bindingDescription_{};
  std::vector<VkVertexInputAttributeDescription> attributeDescriptions_;

  AllocatedBuffer vertexBuffer_{};
  AllocatedBuffer indexBuffer_{};
};

}
