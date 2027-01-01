/*
 * SoftGLRender
 * @author 	: keith@robot9.me
 *
 */

#include <cstdint>
#include "VKContext.h"
#include <algorithm>
#include <cstring>
#include "Base/Logger.h"
#include "Base/Timer.h"
#include "VKGLInterop.h"
#include "VulkanUtils.h"

#pragma clang diagnostic push

#pragma clang diagnostic ignored "-Wunknown-warning-option"
#pragma clang diagnostic ignored "-Wdeprecated-copy"
#pragma clang diagnostic ignored "-Wimplicit-fallthrough"
#pragma clang diagnostic ignored "-Wmissing-field-initializers"
#pragma clang diagnostic ignored "-Wundef"
#pragma clang diagnostic ignored "-Wunused-private-field"
#pragma clang diagnostic ignored "-Wunused-variable"
#pragma clang diagnostic ignored "-Wweak-vtables"
#pragma clang diagnostic ignored "-Wnullability-completeness"
#pragma clang diagnostic ignored "-Wextra-semi"
#pragma clang diagnostic ignored "-Wc++98-compat-extra-semi"

#define VMA_IMPLEMENTATION
#include "vk_mem_alloc.h"

#pragma clang diagnostic pop

namespace SoftGL {

const std::vector<const char *> kValidationLayers = {
    "VK_LAYER_KHRONOS_validation",
};

const std::vector<const char *> kRequiredInstanceExtensions = {
    VK_KHR_GET_PHYSICAL_DEVICE_PROPERTIES_2_EXTENSION_NAME,
};

const std::vector<const char *> kRequiredDeviceExtensions = {};

constexpr const char *kPortabilitySubsetExtensionName = "VK_KHR_portability_subset";

static VKAPI_ATTR VkBool32 VKAPI_CALL vkDebugCallback(VkDebugUtilsMessageSeverityFlagBitsEXT messageSeverity,
                                                      VkDebugUtilsMessageTypeFlagsEXT /*messageType*/,
                                                      const VkDebugUtilsMessengerCallbackDataEXT *pCallbackData,
                                                      void * /*pUserData*/) {
  LogLevel level = LOG_INFO;
  switch (messageSeverity) {
    case VK_DEBUG_UTILS_MESSAGE_SEVERITY_VERBOSE_BIT_EXT:
    case VK_DEBUG_UTILS_MESSAGE_SEVERITY_INFO_BIT_EXT:
      level = LOG_INFO;
#ifndef VULKAN_LOG_INFO
      return VK_FALSE;
#else
      break;
#endif
    case VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT:
      level = LOG_WARNING;
      break;
    case VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT:
      level = LOG_ERROR;
      break;
    default:
      break;
  }
  SoftGL::Logger::log(level, __FILE__, __LINE__, "validation layer: %s", pCallbackData->pMessage);
  return VK_FALSE;
}

static VkDeviceSize alignUp(VkDeviceSize value, VkDeviceSize alignment) {
  if (alignment <= 1) {
    return value;
  }
  return (value + alignment - 1) & ~(alignment - 1);
}

// ---------------------------------------------------------------------------
// UniformArena
// ---------------------------------------------------------------------------

UniformSlice UniformArena::allocate(VmaAllocator allocator, VkDeviceSize size, VkDeviceSize alignment) {
  VkDeviceSize alignedOffset = alignUp(offset_, alignment);
  if (chunkIdx_ >= chunks_.size() || alignedOffset + size > chunks_[chunkIdx_].size) {
    if (chunkIdx_ < chunks_.size()) {
      chunkIdx_++;
    }
    while (chunkIdx_ < chunks_.size() && size > chunks_[chunkIdx_].size) {
      chunkIdx_++;
    }
    if (chunkIdx_ >= chunks_.size()) {
      AllocatedBuffer chunk{};
      VkDeviceSize chunkSize = std::max(kDefaultChunkSize, alignUp(size, alignment));

      VkBufferCreateInfo bufferInfo{};
      bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
      bufferInfo.size = chunkSize;
      bufferInfo.usage = VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT;
      bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

      VmaAllocationCreateInfo allocInfo{};
      allocInfo.flags = VMA_ALLOCATION_CREATE_MAPPED_BIT;
      allocInfo.usage = VMA_MEMORY_USAGE_CPU_TO_GPU;
      // VMA CPU_TO_GPU only requires HOST_VISIBLE. MoltenVK can pick a DEVICE_LOCAL
      // host-visible type that is not HOST_COHERENT, so uniform writes must be flushed.
      allocInfo.requiredFlags = VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;

      VK_CHECK(vmaCreateBuffer(allocator, &bufferInfo, &allocInfo, &chunk.buffer, &chunk.allocation, &chunk.allocInfo));
      chunk.size = chunkSize;
      chunks_.push_back(chunk);
      chunkIdx_ = chunks_.size() - 1;
    }
    alignedOffset = 0;
  }

  auto &chunk = chunks_[chunkIdx_];
  offset_ = alignedOffset + size;

  UniformSlice slice{};
  slice.buffer = chunk.buffer;
  slice.allocation = chunk.allocation;
  slice.offset = alignedOffset;
  slice.range = size;
  slice.mapped = static_cast<uint8_t *>(chunk.allocInfo.pMappedData) + alignedOffset;
  return slice;
}

void UniformArena::destroy(VmaAllocator allocator) {
  for (auto &chunk : chunks_) {
    chunk.destroy(allocator);
  }
  chunks_.clear();
  chunkIdx_ = 0;
  offset_ = 0;
}

// ---------------------------------------------------------------------------
// DescriptorAllocator
// ---------------------------------------------------------------------------

VkDescriptorPool DescriptorAllocator::createPool(VkDevice device) {
  constexpr uint32_t kMaxSetsPerPool = 128;
  VkDescriptorPoolSize poolSizes[] = {
      {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, kMaxSetsPerPool * 4},
      {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, kMaxSetsPerPool * 8},
  };

  VkDescriptorPoolCreateInfo poolInfo{};
  poolInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
  poolInfo.poolSizeCount = 2;
  poolInfo.pPoolSizes = poolSizes;
  poolInfo.maxSets = kMaxSetsPerPool;

  VkDescriptorPool pool = VK_NULL_HANDLE;
  VK_CHECK(vkCreateDescriptorPool(device, &poolInfo, nullptr, &pool));
  return pool;
}

void DescriptorAllocator::reset(VkDevice device) {
  for (size_t i = 0; i <= currentPool_ && i < pools_.size(); i++) {
    VK_CHECK(vkResetDescriptorPool(device, pools_[i], 0));
  }
  currentPool_ = 0;
}

VkDescriptorSet DescriptorAllocator::allocate(VkDevice device, VkDescriptorSetLayout layout) {
  if (pools_.empty()) {
    pools_.push_back(createPool(device));
  }

  VkDescriptorSetAllocateInfo allocInfo{};
  allocInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
  allocInfo.descriptorPool = pools_[currentPool_];
  allocInfo.descriptorSetCount = 1;
  allocInfo.pSetLayouts = &layout;

  VkDescriptorSet set = VK_NULL_HANDLE;
  VkResult ret = vkAllocateDescriptorSets(device, &allocInfo, &set);
  if (ret == VK_ERROR_OUT_OF_POOL_MEMORY || ret == VK_ERROR_FRAGMENTED_POOL) {
    currentPool_++;
    if (currentPool_ >= pools_.size()) {
      pools_.push_back(createPool(device));
    }
    allocInfo.descriptorPool = pools_[currentPool_];
    VK_CHECK(vkAllocateDescriptorSets(device, &allocInfo, &set));
  } else if (ret != VK_SUCCESS) {
    LOGE("vkAllocateDescriptorSets failed: %s", vkResultStr(ret));
  }
  return set;
}

void DescriptorAllocator::destroy(VkDevice device) {
  for (auto pool : pools_) {
    vkDestroyDescriptorPool(device, pool, nullptr);
  }
  pools_.clear();
  currentPool_ = 0;
}

// ---------------------------------------------------------------------------
// VKContext
// ---------------------------------------------------------------------------

bool VKContext::isRuntimeAvailable() {
  static int cached = -1;
  if (cached >= 0) {
    return cached == 1;
  }

  uint32_t extensionCount = 0;
  if (vkEnumerateInstanceExtensionProperties(nullptr, &extensionCount, nullptr) != VK_SUCCESS) {
    cached = 0;
    return false;
  }

  std::vector<VkExtensionProperties> props(extensionCount);
  if (extensionCount > 0 &&
      vkEnumerateInstanceExtensionProperties(nullptr, &extensionCount, props.data()) != VK_SUCCESS) {
    cached = 0;
    return false;
  }

  std::vector<const char *> extensions;
#ifdef PLATFORM_OSX
  bool hasPortability = false;
  for (const auto &ext : props) {
    if (strcmp(ext.extensionName, VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME) == 0) {
      hasPortability = true;
      break;
    }
  }
  if (hasPortability) {
    extensions.push_back(VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME);
  }
#endif

  VkApplicationInfo appInfo{};
  appInfo.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
  appInfo.pApplicationName = "SoftGLRender";
  appInfo.apiVersion = VK_API_VERSION_1_0;

  VkInstanceCreateInfo createInfo{};
  createInfo.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
  createInfo.pApplicationInfo = &appInfo;
#ifdef PLATFORM_OSX
  if (hasPortability) {
    createInfo.flags |= VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR;
  }
#endif
  createInfo.enabledExtensionCount = static_cast<uint32_t>(extensions.size());
  createInfo.ppEnabledExtensionNames = extensions.empty() ? nullptr : extensions.data();

  VkInstance instance = VK_NULL_HANDLE;
  if (vkCreateInstance(&createInfo, nullptr, &instance) != VK_SUCCESS) {
    cached = 0;
    return false;
  }

  uint32_t deviceCount = 0;
  VkResult ret = vkEnumeratePhysicalDevices(instance, &deviceCount, nullptr);
  vkDestroyInstance(instance, nullptr);

  cached = (ret == VK_SUCCESS && deviceCount > 0) ? 1 : 0;
  return cached == 1;
}

bool VKContext::create(bool debugOutput) {
  FUNCTION_TIMED("VKContext::create");
#define EXEC_VULKAN_STEP(step)                  \
  if (!step()) {                                \
    LOGE("initVulkan error: %s failed", #step); \
    return false;                               \
  }

  debugOutput_ = debugOutput;
  instanceExtensions_.clear();
  deviceExtensions_.clear();
  VKGLInterop::setVkExtensionsAvailable(true);

  uint32_t extensionCount = 0;
  vkEnumerateInstanceExtensionProperties(nullptr, &extensionCount, nullptr);
  std::vector<VkExtensionProperties> instanceExtensions(extensionCount);
  vkEnumerateInstanceExtensionProperties(nullptr, &extensionCount, instanceExtensions.data());
  for (const auto &ext : instanceExtensions) {
    instanceExtensions_[ext.extensionName] = ext;
  }

  EXEC_VULKAN_STEP(createInstance)
  EXEC_VULKAN_STEP(setupDebugMessenger)
  EXEC_VULKAN_STEP(pickPhysicalDevice)
  EXEC_VULKAN_STEP(createLogicalDevice)
  EXEC_VULKAN_STEP(createFrameContexts)

  VmaAllocatorCreateInfo allocatorCreateInfo{};
  allocatorCreateInfo.vulkanApiVersion = VK_API_VERSION_1_2;
  allocatorCreateInfo.physicalDevice = physicalDevice_;
  allocatorCreateInfo.device = device_;
  allocatorCreateInfo.instance = instance_;
  allocatorCreateInfo.pVulkanFunctions = nullptr;

  VkResult vmaRet = vmaCreateAllocator(&allocatorCreateInfo, &allocator_);
  if (vmaRet != VK_SUCCESS) {
    LOGE("VkResult: %s, %s:%d, vmaCreateAllocator", vkResultStr(vmaRet), __FILE__, __LINE__);
    return false;
  }

  VKGLInterop::checkFunctionsAvailable(deviceUUID_);
  return true;
}

void VKContext::destroy() {
  FUNCTION_TIMED("VKContext::destroy");

  if (device_ != VK_NULL_HANDLE) {
    vkDeviceWaitIdle(device_);
  }

  for (auto &frame : frames_) {
    frame.uniformArena.destroy(allocator_);
    frame.descriptorAllocator.destroy(device_);
    if (frame.inFlightFence != VK_NULL_HANDLE) {
      vkDestroyFence(device_, frame.inFlightFence, nullptr);
      frame.inFlightFence = VK_NULL_HANDLE;
    }
    if (frame.cmdPool != VK_NULL_HANDLE) {
      vkDestroyCommandPool(device_, frame.cmdPool, nullptr);
      frame.cmdPool = VK_NULL_HANDLE;
    }
    frame.cmdBuffer = VK_NULL_HANDLE;
  }

  if (immediateFence_ != VK_NULL_HANDLE) {
    vkDestroyFence(device_, immediateFence_, nullptr);
    immediateFence_ = VK_NULL_HANDLE;
  }
  if (immediateCmdPool_ != VK_NULL_HANDLE) {
    vkDestroyCommandPool(device_, immediateCmdPool_, nullptr);
    immediateCmdPool_ = VK_NULL_HANDLE;
  }
  immediateCmdBuffer_ = VK_NULL_HANDLE;

  if (allocator_ != VK_NULL_HANDLE) {
    vmaDestroyAllocator(allocator_);
    allocator_ = VK_NULL_HANDLE;
  }

  if (debugOutput_ && debugMessenger_ != VK_NULL_HANDLE) {
    if (VKLoader::vkDestroyDebugUtilsMessengerEXT != nullptr) {
      VKLoader::vkDestroyDebugUtilsMessengerEXT(instance_, debugMessenger_, nullptr);
    }
    debugMessenger_ = VK_NULL_HANDLE;
  }

  if (device_ != VK_NULL_HANDLE) {
    vkDestroyDevice(device_, nullptr);
    device_ = VK_NULL_HANDLE;
  }
  if (instance_ != VK_NULL_HANDLE) {
    vkDestroyInstance(instance_, nullptr);
    instance_ = VK_NULL_HANDLE;
  }
}

VkCommandBuffer VKContext::beginFrame() {
  auto &frame = frames_[frameIndex_];

  VK_CHECK(vkWaitForFences(device_, 1, &frame.inFlightFence, VK_TRUE, UINT64_MAX));
  VK_CHECK(vkResetFences(device_, 1, &frame.inFlightFence));

  VK_CHECK(vkResetCommandPool(device_, frame.cmdPool, 0));
  frame.descriptorAllocator.reset(device_);
  frame.uniformArena.reset();

  VkCommandBufferBeginInfo beginInfo{};
  beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
  beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
  VK_CHECK(vkBeginCommandBuffer(frame.cmdBuffer, &beginInfo));

  return frame.cmdBuffer;
}

void VKContext::endFrame(const std::vector<VkSemaphore> &waitSemaphores,
                         const std::vector<VkSemaphore> &signalSemaphores) {
  auto &frame = frames_[frameIndex_];
  VK_CHECK(vkEndCommandBuffer(frame.cmdBuffer));

  std::vector<VkPipelineStageFlags> waitStageMasks(waitSemaphores.size(), VK_PIPELINE_STAGE_ALL_COMMANDS_BIT);

  VkSubmitInfo submitInfo{};
  submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
  submitInfo.commandBufferCount = 1;
  submitInfo.pCommandBuffers = &frame.cmdBuffer;
  submitInfo.waitSemaphoreCount = static_cast<uint32_t>(waitSemaphores.size());
  submitInfo.pWaitSemaphores = waitSemaphores.empty() ? nullptr : waitSemaphores.data();
  submitInfo.pWaitDstStageMask = waitStageMasks.empty() ? nullptr : waitStageMasks.data();
  submitInfo.signalSemaphoreCount = static_cast<uint32_t>(signalSemaphores.size());
  submitInfo.pSignalSemaphores = signalSemaphores.empty() ? nullptr : signalSemaphores.data();

  VK_CHECK(vkQueueSubmit(graphicsQueue_, 1, &submitInfo, frame.inFlightFence));
  frameIndex_ = (frameIndex_ + 1) % kMaxFramesInFlight;
}

UniformSlice VKContext::allocateUniform(VkDeviceSize size) {
  VkDeviceSize alignment = std::max<VkDeviceSize>(1, deviceProperties_.limits.minUniformBufferOffsetAlignment);
  return frames_[frameIndex_].uniformArena.allocate(allocator_, size, alignment);
}

VkDescriptorSet VKContext::allocateDescriptorSet(VkDescriptorSetLayout layout) {
  return frames_[frameIndex_].descriptorAllocator.allocate(device_, layout);
}

void VKContext::submitImmediate(const std::function<void(VkCommandBuffer)> &fn) {
  VK_CHECK(vkResetCommandPool(device_, immediateCmdPool_, 0));

  VkCommandBufferBeginInfo beginInfo{};
  beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
  beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
  VK_CHECK(vkBeginCommandBuffer(immediateCmdBuffer_, &beginInfo));

  fn(immediateCmdBuffer_);

  VK_CHECK(vkEndCommandBuffer(immediateCmdBuffer_));

  VkSubmitInfo submitInfo{};
  submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
  submitInfo.commandBufferCount = 1;
  submitInfo.pCommandBuffers = &immediateCmdBuffer_;

  VK_CHECK(vkResetFences(device_, 1, &immediateFence_));
  VK_CHECK(vkQueueSubmit(graphicsQueue_, 1, &submitInfo, immediateFence_));
  VK_CHECK(vkWaitForFences(device_, 1, &immediateFence_, VK_TRUE, UINT64_MAX));
}

uint32_t VKContext::getMemoryTypeIndex(uint32_t typeBits, VkMemoryPropertyFlags properties) const {
  for (uint32_t i = 0; i < deviceMemoryProperties_.memoryTypeCount; i++) {
    if ((typeBits & 1u) == 1u) {
      if ((deviceMemoryProperties_.memoryTypes[i].propertyFlags & properties) == properties) {
        return i;
      }
    }
    typeBits >>= 1u;
  }
  return VK_MAX_MEMORY_TYPES;
}

bool VKContext::createInstance() {
  if (debugOutput_ && !checkValidationLayerSupport()) {
    LOGE("validation layers requested, but not available!");
    return false;
  }

  VkApplicationInfo appInfo{};
  appInfo.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
  appInfo.pApplicationName = "SoftGLRender";
  appInfo.applicationVersion = VK_MAKE_VERSION(1, 0, 0);
  appInfo.pEngineName = "VulkanRenderer";
  appInfo.engineVersion = VK_MAKE_VERSION(1, 0, 0);
  appInfo.apiVersion = VK_API_VERSION_1_2;

  VkInstanceCreateInfo createInfo{};
  createInfo.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
  createInfo.pApplicationInfo = &appInfo;

  auto extensions = kRequiredInstanceExtensions;
#ifdef PLATFORM_OSX
  if (instanceExtensions_.find(VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME) != instanceExtensions_.end()) {
    createInfo.flags |= VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR;
    extensions.push_back(VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME);
  }
#endif
  if (debugOutput_) {
    extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
  }
  const auto &glInteropExt = VKGLInterop::getRequiredInstanceExtensions();
  if (extensionsExist(glInteropExt, instanceExtensions_)) {
    extensions.insert(extensions.end(), glInteropExt.begin(), glInteropExt.end());
  } else {
    LOGD("VKGLInterop optional instance extensions not found");
    VKGLInterop::setVkExtensionsAvailable(false);
  }
  createInfo.enabledExtensionCount = static_cast<uint32_t>(extensions.size());
  createInfo.ppEnabledExtensionNames = extensions.data();

  VkDebugUtilsMessengerCreateInfoEXT debugCreateInfo{};
  if (debugOutput_) {
    createInfo.enabledLayerCount = static_cast<uint32_t>(kValidationLayers.size());
    createInfo.ppEnabledLayerNames = kValidationLayers.data();
    populateDebugMessengerCreateInfo(debugCreateInfo);
    createInfo.pNext = &debugCreateInfo;
  } else {
    createInfo.enabledLayerCount = 0;
    createInfo.pNext = nullptr;
  }

  VkResult ret = vkCreateInstance(&createInfo, nullptr, &instance_);
  if (ret != VK_SUCCESS) {
    LOGE("VkResult: %s, %s:%d, vkCreateInstance", vkResultStr(ret), __FILE__, __LINE__);
    return false;
  }

  VKLoader::init(instance_);
  return true;
}

bool VKContext::setupDebugMessenger() {
  if (!debugOutput_) {
    return true;
  }

  VkDebugUtilsMessengerCreateInfoEXT createInfo{};
  populateDebugMessengerCreateInfo(createInfo);

  VkResult ret = VK_ERROR_EXTENSION_NOT_PRESENT;
  if (VKLoader::vkCreateDebugUtilsMessengerEXT != nullptr) {
    ret = VKLoader::vkCreateDebugUtilsMessengerEXT(instance_, &createInfo, nullptr, &debugMessenger_);
  }
  if (ret != VK_SUCCESS) {
    LOGE("VkResult: %s, %s:%d, vkCreateDebugUtilsMessengerEXT", vkResultStr(ret), __FILE__, __LINE__);
    return false;
  }
  return true;
}

bool VKContext::pickPhysicalDevice() {
  uint32_t deviceCount = 0;
  VK_CHECK(vkEnumeratePhysicalDevices(instance_, &deviceCount, nullptr));
  if (deviceCount == 0) {
    LOGE("failed to find GPUs with Vulkan support");
    return false;
  }

  std::vector<VkPhysicalDevice> devices(deviceCount);
  VK_CHECK(vkEnumeratePhysicalDevices(instance_, &deviceCount, devices.data()));

  int bestScore = -1;
  for (const auto &device : devices) {
    QueueFamilyIndices indices = findQueueFamilies(device);
    if (!indices.isComplete()) {
      continue;
    }

    VkPhysicalDeviceIDProperties idProps{};
    idProps.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES;
    VkPhysicalDeviceProperties2 props2{};
    props2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2;
    props2.pNext = &idProps;
    vkGetPhysicalDeviceProperties2(device, &props2);

    int score = 0;
    if (VKGLInterop::matchesGLDeviceUUID(idProps.deviceUUID)) {
      score += 1000;
    }
    if (props2.properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU) {
      score += 100;
    } else if (props2.properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU) {
      score += 50;
    }

    if (score > bestScore) {
      bestScore = score;
      queueIndices_ = indices;
      physicalDevice_ = device;
      std::memcpy(deviceUUID_, idProps.deviceUUID, VK_UUID_SIZE);
    }
  }

  if (physicalDevice_ != VK_NULL_HANDLE) {
    vkGetPhysicalDeviceProperties(physicalDevice_, &deviceProperties_);
    vkGetPhysicalDeviceMemoryProperties(physicalDevice_, &deviceMemoryProperties_);

    uint32_t extensionCount = 0;
    vkEnumerateDeviceExtensionProperties(physicalDevice_, nullptr, &extensionCount, nullptr);
    std::vector<VkExtensionProperties> deviceExtensions(extensionCount);
    vkEnumerateDeviceExtensionProperties(physicalDevice_, nullptr, &extensionCount, deviceExtensions.data());
    for (const auto &ext : deviceExtensions) {
      deviceExtensions_[ext.extensionName] = ext;
    }
  }

  return physicalDevice_ != VK_NULL_HANDLE;
}

bool VKContext::createLogicalDevice() {
  VkDeviceQueueCreateInfo queueCreateInfo{};
  queueCreateInfo.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
  queueCreateInfo.queueFamilyIndex = static_cast<uint32_t>(queueIndices_.graphicsFamily);
  queueCreateInfo.queueCount = 1;
  float queuePriority = 1.0f;
  queueCreateInfo.pQueuePriorities = &queuePriority;

  VkPhysicalDeviceFeatures supportedFeatures{};
  vkGetPhysicalDeviceFeatures(physicalDevice_, &supportedFeatures);

  deviceFeatures_ = {};
  deviceFeatures_.fillModeNonSolid = supportedFeatures.fillModeNonSolid;
  deviceFeatures_.wideLines = supportedFeatures.wideLines;

  VkDeviceCreateInfo createInfo{};
  createInfo.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
  createInfo.pQueueCreateInfos = &queueCreateInfo;
  createInfo.queueCreateInfoCount = 1;
  createInfo.pEnabledFeatures = &deviceFeatures_;

  auto extensions = kRequiredDeviceExtensions;
#ifdef PLATFORM_OSX
  if (deviceExtensions_.find(kPortabilitySubsetExtensionName) != deviceExtensions_.end()) {
    extensions.push_back(kPortabilitySubsetExtensionName);
  }
#endif
  const auto &glInteropExt = VKGLInterop::getRequiredDeviceExtensions();
  if (extensionsExist(glInteropExt, deviceExtensions_)) {
    extensions.insert(extensions.end(), glInteropExt.begin(), glInteropExt.end());
  } else {
    LOGD("VKGLInterop optional device extensions not found");
    VKGLInterop::setVkExtensionsAvailable(false);
  }
  createInfo.enabledExtensionCount = static_cast<uint32_t>(extensions.size());
  createInfo.ppEnabledExtensionNames = extensions.data();

  VkResult ret = vkCreateDevice(physicalDevice_, &createInfo, nullptr, &device_);
  if (ret != VK_SUCCESS) {
    LOGE("VkResult: %s, %s:%d, vkCreateDevice", vkResultStr(ret), __FILE__, __LINE__);
    return false;
  }
  vkGetDeviceQueue(device_, static_cast<uint32_t>(queueIndices_.graphicsFamily), 0, &graphicsQueue_);
  return true;
}

bool VKContext::createFrameContexts() {
  VkCommandPoolCreateInfo poolInfo{};
  poolInfo.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
  poolInfo.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
  poolInfo.queueFamilyIndex = static_cast<uint32_t>(queueIndices_.graphicsFamily);

  VkFenceCreateInfo fenceSignaled{};
  fenceSignaled.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
  fenceSignaled.flags = VK_FENCE_CREATE_SIGNALED_BIT;

  for (auto &frame : frames_) {
    VK_CHECK(vkCreateCommandPool(device_, &poolInfo, nullptr, &frame.cmdPool));

    VkCommandBufferAllocateInfo allocInfo{};
    allocInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    allocInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    allocInfo.commandPool = frame.cmdPool;
    allocInfo.commandBufferCount = 1;
    VK_CHECK(vkAllocateCommandBuffers(device_, &allocInfo, &frame.cmdBuffer));

    VK_CHECK(vkCreateFence(device_, &fenceSignaled, nullptr, &frame.inFlightFence));
  }

  VK_CHECK(vkCreateCommandPool(device_, &poolInfo, nullptr, &immediateCmdPool_));
  VkCommandBufferAllocateInfo immAlloc{};
  immAlloc.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
  immAlloc.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
  immAlloc.commandPool = immediateCmdPool_;
  immAlloc.commandBufferCount = 1;
  VK_CHECK(vkAllocateCommandBuffers(device_, &immAlloc, &immediateCmdBuffer_));

  VkFenceCreateInfo immFenceInfo{};
  immFenceInfo.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
  VK_CHECK(vkCreateFence(device_, &immFenceInfo, nullptr, &immediateFence_));

  frameIndex_ = 0;
  return true;
}

bool VKContext::checkValidationLayerSupport() {
  uint32_t layerCount = 0;
  VK_CHECK(vkEnumerateInstanceLayerProperties(&layerCount, nullptr));
  std::vector<VkLayerProperties> availableLayers(layerCount);
  VK_CHECK(vkEnumerateInstanceLayerProperties(&layerCount, availableLayers.data()));

  for (const char *layerName : kValidationLayers) {
    bool found = false;
    for (const auto &layerProperties : availableLayers) {
      if (std::strcmp(layerName, layerProperties.layerName) == 0) {
        found = true;
        break;
      }
    }
    if (!found) {
      return false;
    }
  }
  return true;
}

void VKContext::populateDebugMessengerCreateInfo(VkDebugUtilsMessengerCreateInfoEXT &createInfo) {
  createInfo = {};
  createInfo.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT;
  createInfo.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_VERBOSE_BIT_EXT |
                               VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT |
                               VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
  createInfo.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT |
                           VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT |
                           VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
  createInfo.pfnUserCallback = vkDebugCallback;
}

QueueFamilyIndices VKContext::findQueueFamilies(VkPhysicalDevice physicalDevice) {
  uint32_t queueFamilyCount = 0;
  vkGetPhysicalDeviceQueueFamilyProperties(physicalDevice, &queueFamilyCount, nullptr);
  std::vector<VkQueueFamilyProperties> queueFamilies(queueFamilyCount);
  vkGetPhysicalDeviceQueueFamilyProperties(physicalDevice, &queueFamilyCount, queueFamilies.data());

  QueueFamilyIndices indices;
  for (size_t i = 0; i < queueFamilies.size(); i++) {
    if (queueFamilies[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) {
      indices.graphicsFamily = static_cast<int32_t>(i);
      break;
    }
  }
  return indices;
}

void VKContext::createGPUBuffer(AllocatedBuffer &buffer, VkDeviceSize size, VkBufferUsageFlags usage) {
  VkBufferCreateInfo bufferInfo{};
  bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
  bufferInfo.size = size;
  bufferInfo.usage = usage | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
  bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

  VmaAllocationCreateInfo allocInfo{};
  allocInfo.usage = VMA_MEMORY_USAGE_GPU_ONLY;

  VK_CHECK(vmaCreateBuffer(allocator_, &bufferInfo, &allocInfo, &buffer.buffer, &buffer.allocation, &buffer.allocInfo));
  buffer.size = size;
}

void VKContext::createStagingBuffer(AllocatedBuffer &buffer, VkDeviceSize size) {
  VkBufferCreateInfo bufferInfo{};
  bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
  bufferInfo.size = size;
  bufferInfo.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
  bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

  VmaAllocationCreateInfo allocInfo{};
  allocInfo.flags = VMA_ALLOCATION_CREATE_MAPPED_BIT;
  allocInfo.usage = VMA_MEMORY_USAGE_CPU_ONLY;

  VK_CHECK(vmaCreateBuffer(allocator_, &bufferInfo, &allocInfo, &buffer.buffer, &buffer.allocation, &buffer.allocInfo));
  buffer.size = size;
}

void VKContext::createReadbackBuffer(AllocatedBuffer &buffer, VkDeviceSize size) {
  VkBufferCreateInfo bufferInfo{};
  bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
  bufferInfo.size = size;
  bufferInfo.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
  bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

  VmaAllocationCreateInfo allocInfo{};
  allocInfo.flags = VMA_ALLOCATION_CREATE_MAPPED_BIT;
  allocInfo.usage = VMA_MEMORY_USAGE_GPU_TO_CPU;

  VK_CHECK(vmaCreateBuffer(allocator_, &bufferInfo, &allocInfo, &buffer.buffer, &buffer.allocation, &buffer.allocInfo));
  buffer.size = size;
}

bool VKContext::createImageVMA(AllocatedImage &image, const VkImageCreateInfo &imageInfo, bool preferLazy) {
  VmaAllocationCreateInfo allocInfo{};
  allocInfo.usage = preferLazy ? VMA_MEMORY_USAGE_GPU_LAZILY_ALLOCATED : VMA_MEMORY_USAGE_GPU_ONLY;

  VmaAllocationInfo outInfo{};
  VkResult ret = vmaCreateImage(allocator_, &imageInfo, &allocInfo, &image.image, &image.allocation, &outInfo);
  if (ret != VK_SUCCESS && preferLazy) {
    allocInfo.usage = VMA_MEMORY_USAGE_GPU_ONLY;
    ret = vmaCreateImage(allocator_, &imageInfo, &allocInfo, &image.image, &image.allocation, &outInfo);
  }
  if (ret != VK_SUCCESS) {
    LOGE("vmaCreateImage failed: %s", vkResultStr(ret));
    return false;
  }
  image.allocationSize = outInfo.size;
  return true;
}

bool VKContext::createImageDedicated(AllocatedImage &image, const VkImageCreateInfo &imageInfo,
                                     VkMemoryPropertyFlags properties, const void *allocPNext) {
  VK_CHECK(vkCreateImage(device_, &imageInfo, nullptr, &image.image));

  VkMemoryRequirements memReqs{};
  vkGetImageMemoryRequirements(device_, image.image, &memReqs);
  image.allocationSize = memReqs.size;

  VkMemoryDedicatedAllocateInfo dedicatedAllocInfo{};
  dedicatedAllocInfo.sType = VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO;
  dedicatedAllocInfo.pNext = allocPNext;
  dedicatedAllocInfo.image = image.image;
  dedicatedAllocInfo.buffer = VK_NULL_HANDLE;

  VkMemoryAllocateInfo memAllocInfo{};
  memAllocInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
  memAllocInfo.pNext = &dedicatedAllocInfo;
  memAllocInfo.allocationSize = memReqs.size;
  memAllocInfo.memoryTypeIndex = getMemoryTypeIndex(memReqs.memoryTypeBits, properties);
  if (memAllocInfo.memoryTypeIndex == VK_MAX_MEMORY_TYPES) {
    LOGE("vulkan memory type not available, property flags: 0x%x", properties);
    return false;
  }
  VK_CHECK(vkAllocateMemory(device_, &memAllocInfo, nullptr, &image.memory));
  VK_CHECK(vkBindImageMemory(device_, image.image, image.memory, 0));
  return true;
}

bool VKContext::linearBlitAvailable(VkFormat format) const {
  VkFormatProperties formatProperties{};
  vkGetPhysicalDeviceFormatProperties(physicalDevice_, format, &formatProperties);
  return (formatProperties.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT) != 0;
}

bool VKContext::extensionsExist(const std::vector<const char *> &requiredExtensions,
                                const std::unordered_map<std::string, VkExtensionProperties> &availableExtensions) {
  for (const auto &reqExt : requiredExtensions) {
    if (availableExtensions.find(reqExt) == availableExtensions.end()) {
      return false;
    }
  }
  return true;
}

}
