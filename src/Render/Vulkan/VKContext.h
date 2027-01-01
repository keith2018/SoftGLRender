/*
 * SoftGLRender
 * @author 	: keith@robot9.me
 *
 */

#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>
#include "VulkanLoader.h"

#pragma clang diagnostic ignored "-Wc++98-compat-extra-semi"
#define VMA_VULKAN_VERSION 1002000  // Vulkan 1.2
#include "vk_mem_alloc.h"

namespace SoftGL {

constexpr uint32_t kMaxFramesInFlight = 2;

struct QueueFamilyIndices {
  int32_t graphicsFamily = -1;

  bool isComplete() const {
    return graphicsFamily >= 0;
  }
};

struct AllocatedImage {
  VkImage image = VK_NULL_HANDLE;
  VmaAllocation allocation = VK_NULL_HANDLE;  // non-null for VMA-managed images
  VkDeviceMemory memory = VK_NULL_HANDLE;     // non-null for dedicated external-memory images
  VkDeviceSize allocationSize = 0;

  void destroy(VkDevice device, VmaAllocator allocator) {
    if (allocation != VK_NULL_HANDLE) {
      vmaDestroyImage(allocator, image, allocation);
    } else {
      if (image != VK_NULL_HANDLE) {
        vkDestroyImage(device, image, nullptr);
      }
      if (memory != VK_NULL_HANDLE) {
        vkFreeMemory(device, memory, nullptr);
      }
    }
    image = VK_NULL_HANDLE;
    allocation = VK_NULL_HANDLE;
    memory = VK_NULL_HANDLE;
    allocationSize = 0;
  }
};

struct AllocatedBuffer {
  VkBuffer buffer = VK_NULL_HANDLE;
  VmaAllocation allocation = VK_NULL_HANDLE;
  VmaAllocationInfo allocInfo{};
  VkDeviceSize size = 0;

  void destroy(VmaAllocator allocator) {
    if (buffer != VK_NULL_HANDLE) {
      vmaDestroyBuffer(allocator, buffer, allocation);
    }
    buffer = VK_NULL_HANDLE;
    allocation = VK_NULL_HANDLE;
    size = 0;
  }
};

struct UniformSlice {
  VkBuffer buffer = VK_NULL_HANDLE;
  VmaAllocation allocation = VK_NULL_HANDLE;
  VkDeviceSize offset = 0;
  VkDeviceSize range = 0;
  void *mapped = nullptr;
};

// Per-frame linear arena for uniform buffers (zero reallocation UAF, O(1) reset per frame)
class UniformArena {
 public:
  void reset() {
    chunkIdx_ = 0;
    offset_ = 0;
  }

  UniformSlice allocate(VmaAllocator allocator, VkDeviceSize size, VkDeviceSize alignment);
  void destroy(VmaAllocator allocator);

 private:
  static constexpr VkDeviceSize kDefaultChunkSize = 64 * 1024;
  std::vector<AllocatedBuffer> chunks_;
  size_t chunkIdx_ = 0;
  VkDeviceSize offset_ = 0;
};

// Per-frame dynamically growing VkDescriptorPool chain (reset wholesale on frame start)
class DescriptorAllocator {
 public:
  void reset(VkDevice device);
  VkDescriptorSet allocate(VkDevice device, VkDescriptorSetLayout layout);
  void destroy(VkDevice device);

 private:
  VkDescriptorPool createPool(VkDevice device);

 private:
  std::vector<VkDescriptorPool> pools_;
  size_t currentPool_ = 0;
};

struct FrameContext {
  VkCommandPool cmdPool = VK_NULL_HANDLE;
  VkCommandBuffer cmdBuffer = VK_NULL_HANDLE;
  VkFence inFlightFence = VK_NULL_HANDLE;
  UniformArena uniformArena;
  DescriptorAllocator descriptorAllocator;
};

class VKContext {
 public:
  static bool isRuntimeAvailable();

  bool create(bool debugOutput = false);
  void destroy();

  inline const VkInstance &instance() const { return instance_; }
  inline const VkPhysicalDevice &physicalDevice() const { return physicalDevice_; }
  inline const VkDevice &device() const { return device_; }
  inline VkQueue &getGraphicsQueue() { return graphicsQueue_; }
  inline const VkPhysicalDeviceProperties &getPhysicalDeviceProperties() const { return deviceProperties_; }
  inline const VkPhysicalDeviceFeatures &getPhysicalDeviceFeatures() const { return deviceFeatures_; }
  inline const uint8_t *getPhysicalDeviceUUID() const { return deviceUUID_; }
  inline VmaAllocator &allocator() { return allocator_; }

  // Frame-level command recording (Shadow + Main + FXAA share one command buffer per frame)
  VkCommandBuffer beginFrame();
  void endFrame(const std::vector<VkSemaphore> &waitSemaphores = {},
                const std::vector<VkSemaphore> &signalSemaphores = {});
  inline VkCommandBuffer currentFrameCmd() const { return frames_[frameIndex_].cmdBuffer; }

  // Per-frame transient allocations (valid until the frame finishes on GPU)
  UniformSlice allocateUniform(VkDeviceSize size);
  VkDescriptorSet allocateDescriptorSet(VkDescriptorSetLayout layout);

  // One-shot synchronous command execution (uploads, mipmaps, readback)
  void submitImmediate(const std::function<void(VkCommandBuffer)> &fn);

  // Buffer & image helpers
  void createGPUBuffer(AllocatedBuffer &buffer, VkDeviceSize size, VkBufferUsageFlags usage);
  void createStagingBuffer(AllocatedBuffer &buffer, VkDeviceSize size);
  void createReadbackBuffer(AllocatedBuffer &buffer, VkDeviceSize size);
  bool createImageVMA(AllocatedImage &image, const VkImageCreateInfo &imageInfo, bool preferLazy = false);
  bool createImageDedicated(AllocatedImage &image, const VkImageCreateInfo &imageInfo,
                            VkMemoryPropertyFlags properties, const void *allocPNext = nullptr);

  uint32_t getMemoryTypeIndex(uint32_t typeBits, VkMemoryPropertyFlags properties) const;
  bool linearBlitAvailable(VkFormat imageFormat) const;

 private:
  bool createInstance();
  bool setupDebugMessenger();
  bool pickPhysicalDevice();
  bool createLogicalDevice();
  bool createFrameContexts();

  static bool checkValidationLayerSupport();
  static void populateDebugMessengerCreateInfo(VkDebugUtilsMessengerCreateInfoEXT &createInfo);
  static QueueFamilyIndices findQueueFamilies(VkPhysicalDevice physicalDevice);

  static bool extensionsExist(const std::vector<const char *> &requiredExtensions,
                              const std::unordered_map<std::string, VkExtensionProperties> &availableExtensions);

 private:
  bool debugOutput_ = false;
  VkDebugUtilsMessengerEXT debugMessenger_ = VK_NULL_HANDLE;

  VkInstance instance_ = VK_NULL_HANDLE;
  VkPhysicalDevice physicalDevice_ = VK_NULL_HANDLE;
  VkDevice device_ = VK_NULL_HANDLE;

  QueueFamilyIndices queueIndices_;
  VkQueue graphicsQueue_ = VK_NULL_HANDLE;
  VmaAllocator allocator_ = VK_NULL_HANDLE;

  FrameContext frames_[kMaxFramesInFlight]{};
  uint32_t frameIndex_ = 0;

  // Dedicated pool/buffer/fence for synchronous one-shot commands
  VkCommandPool immediateCmdPool_ = VK_NULL_HANDLE;
  VkCommandBuffer immediateCmdBuffer_ = VK_NULL_HANDLE;
  VkFence immediateFence_ = VK_NULL_HANDLE;

  std::unordered_map<std::string, VkExtensionProperties> instanceExtensions_;
  std::unordered_map<std::string, VkExtensionProperties> deviceExtensions_;

  VkPhysicalDeviceProperties deviceProperties_{};
  VkPhysicalDeviceFeatures deviceFeatures_{};
  VkPhysicalDeviceMemoryProperties deviceMemoryProperties_{};
  uint8_t deviceUUID_[VK_UUID_SIZE]{};
};

}
