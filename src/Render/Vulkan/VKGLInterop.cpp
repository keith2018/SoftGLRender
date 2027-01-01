/*
 * SoftGLRender
 * @author 	: keith@robot9.me
 *
 */

#include <cstdint>
#include "VKGLInterop.h"
#include <cstring>
#include "Base/Logger.h"
#include "Render/OpenGL/OpenGLUtils.h"
#include "Render/Vulkan/VulkanUtils.h"

namespace SoftGL {

#ifdef PLATFORM_WINDOWS
constexpr const char *HOST_MEMORY_EXTENSION_NAME = VK_KHR_EXTERNAL_MEMORY_WIN32_EXTENSION_NAME;
constexpr const char *HOST_SEMAPHORE_EXTENSION_NAME = VK_KHR_EXTERNAL_SEMAPHORE_WIN32_EXTENSION_NAME;
#else
constexpr const char *HOST_MEMORY_EXTENSION_NAME = VK_KHR_EXTERNAL_MEMORY_FD_EXTENSION_NAME;
constexpr const char *HOST_SEMAPHORE_EXTENSION_NAME = VK_KHR_EXTERNAL_SEMAPHORE_FD_EXTENSION_NAME;
#endif

bool VKGLInterop::vkExtensionsAvailable_ = true;
bool VKGLInterop::functionsAvailable_ = false;
VkExternalMemoryImageCreateInfo VKGLInterop::extMemoryImageCreateInfo_{};
VkExportMemoryAllocateInfo VKGLInterop::exportMemoryAllocateInfo_{};

const std::vector<const char *> VKGLInterop::requiredInstanceExtensions = {
    VK_KHR_EXTERNAL_SEMAPHORE_CAPABILITIES_EXTENSION_NAME,
    VK_KHR_EXTERNAL_MEMORY_CAPABILITIES_EXTENSION_NAME,
};

const std::vector<const char *> VKGLInterop::requiredDeviceExtensions = {
    VK_KHR_EXTERNAL_SEMAPHORE_EXTENSION_NAME,
    VK_KHR_EXTERNAL_MEMORY_EXTENSION_NAME,
    HOST_SEMAPHORE_EXTENSION_NAME,
    HOST_MEMORY_EXTENSION_NAME,
};

VKGLInterop::~VKGLInterop() {
  destroy();
}

void VKGLInterop::destroy() {
  bool hasGLObjects = (glReady_.glRef != 0 || glComplete_.glRef != 0 || sharedMemory_.glRef != 0);
  if (hasGLObjects && glFinish) {
    glFinish();
  }

  // Delete OpenGL imported objects first before destroying underlying Vulkan objects / memory
  if (glReady_.glRef != 0 && glDeleteSemaphoresEXT) {
    GL_CHECK(glDeleteSemaphoresEXT(1, &glReady_.glRef));
    glReady_.glRef = 0;
  }
  if (glComplete_.glRef != 0 && glDeleteSemaphoresEXT) {
    GL_CHECK(glDeleteSemaphoresEXT(1, &glComplete_.glRef));
    glComplete_.glRef = 0;
  }
  if (sharedMemory_.glRef != 0 && glDeleteMemoryObjectsEXT) {
    GL_CHECK(glDeleteMemoryObjectsEXT(1, &sharedMemory_.glRef));
    sharedMemory_.glRef = 0;
  }

  if (glReady_.vkRef != VK_NULL_HANDLE) {
    vkDestroySemaphore(device_, glReady_.vkRef, nullptr);
    glReady_.vkRef = VK_NULL_HANDLE;
  }
  if (glComplete_.vkRef != VK_NULL_HANDLE) {
    vkDestroySemaphore(device_, glComplete_.vkRef, nullptr);
    glComplete_.vkRef = VK_NULL_HANDLE;
  }

#ifdef PLATFORM_WINDOWS
  if (glReady_.handle != INVALID_HANDLE_VALUE && glReady_.handle != nullptr) {
    CloseHandle(glReady_.handle);
    glReady_.handle = INVALID_HANDLE_VALUE;
  }
  if (glComplete_.handle != INVALID_HANDLE_VALUE && glComplete_.handle != nullptr) {
    CloseHandle(glComplete_.handle);
    glComplete_.handle = INVALID_HANDLE_VALUE;
  }
  if (sharedMemory_.handle != INVALID_HANDLE_VALUE && sharedMemory_.handle != nullptr) {
    CloseHandle(sharedMemory_.handle);
    sharedMemory_.handle = INVALID_HANDLE_VALUE;
  }
#endif
}

bool VKGLInterop::matchesGLDeviceUUID(const uint8_t *vkDeviceUUID) {
  if (!vkDeviceUUID || !glGetIntegerv || !glGetUnsignedBytei_vEXT) {
    return false;
  }

  GLint numUUIDs = 0;
  glGetIntegerv(GL_NUM_DEVICE_UUIDS_EXT, &numUUIDs);
  if (glGetError() != GL_NO_ERROR || numUUIDs <= 0) {
    return false;
  }

  for (GLint i = 0; i < numUUIDs; i++) {
    GLubyte glUUID[VK_UUID_SIZE]{};
    glGetUnsignedBytei_vEXT(GL_DEVICE_UUID_EXT, static_cast<GLuint>(i), glUUID);
    if (glGetError() != GL_NO_ERROR) {
      continue;
    }
    if (memcmp(glUUID, vkDeviceUUID, VK_UUID_SIZE) == 0) {
      return true;
    }
  }
  return false;
}

void VKGLInterop::checkFunctionsAvailable(const uint8_t *vkDeviceUUID) {
  functionsAvailable_ = false;

  // check gl extensions
  if (!glGenSemaphoresEXT || !glImportSemaphore || !glDeleteSemaphoresEXT
      || !glWaitSemaphoreEXT || !glSignalSemaphoreEXT) {
    LOGD("VKGLInterop unavailable: gl extern semaphore functions not found");
    return;
  }

  if (!glCreateMemoryObjectsEXT || !glImportMemory || !glDeleteMemoryObjectsEXT
      || !glTextureStorageMem2DEXT) {
    LOGD("VKGLInterop unavailable: gl extern memory functions not found");
    return;
  }

  // check vulkan extensions
  if (!vkGetSemaphoreHandle || !vkGetMemoryHandle) {
    LOGD("VKGLInterop unavailable: vulkan extension functions not found");
    return;
  }

  // verify OpenGL and Vulkan use the same physical GPU
  if (vkDeviceUUID != nullptr && glGetUnsignedBytei_vEXT != nullptr) {
    if (!matchesGLDeviceUUID(vkDeviceUUID)) {
      LOGW("VKGLInterop disabled: Vulkan physical device UUID does not match OpenGL device");
      return;
    }
  }

  // init structures
  extMemoryImageCreateInfo_.sType = VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO;
  extMemoryImageCreateInfo_.handleTypes = VK_EXTERNAL_MEMORY_HANDLE_TYPE;

  exportMemoryAllocateInfo_.sType = VK_STRUCTURE_TYPE_EXPORT_MEMORY_ALLOCATE_INFO;
  exportMemoryAllocateInfo_.handleTypes = VK_EXTERNAL_MEMORY_HANDLE_TYPE;

  functionsAvailable_ = true;
}

VkSemaphore VKGLInterop::consumeSemaphoreWait() {
  if (!glCompleteSignaled_ || glComplete_.vkRef == VK_NULL_HANDLE) {
    return VK_NULL_HANDLE;
  }
  glCompleteSignaled_ = false;
  return glComplete_.vkRef;
}

VkSemaphore VKGLInterop::markSemaphoreSignal() {
  if (glReady_.vkRef == VK_NULL_HANDLE) {
    return VK_NULL_HANDLE;
  }
  glReadySignaled_ = true;
  return glReady_.vkRef;
}

void VKGLInterop::createSharedSemaphores() {
  // create vulkan object
  VkExportSemaphoreCreateInfo exportSemaphoreCreateInfo{};
  exportSemaphoreCreateInfo.sType = VK_STRUCTURE_TYPE_EXPORT_SEMAPHORE_CREATE_INFO;
  exportSemaphoreCreateInfo.handleTypes = VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE;

  VkSemaphoreCreateInfo semaphoreCreateInfo{};
  semaphoreCreateInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
  semaphoreCreateInfo.pNext = &exportSemaphoreCreateInfo;

  VK_CHECK(vkCreateSemaphore(device_, &semaphoreCreateInfo, nullptr, &glReady_.vkRef));
  VK_CHECK(vkCreateSemaphore(device_, &semaphoreCreateInfo, nullptr, &glComplete_.vkRef));

  VkSemaphoreGetHandleInfo semaphoreGetInfo{};
  semaphoreGetInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_GET_HANDLE_INFO;
  semaphoreGetInfo.handleType = VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE;

  semaphoreGetInfo.semaphore = glReady_.vkRef;
  VK_CHECK(vkGetSemaphoreHandle(device_, &semaphoreGetInfo, &glReady_.handle));
  semaphoreGetInfo.semaphore = glComplete_.vkRef;
  VK_CHECK(vkGetSemaphoreHandle(device_, &semaphoreGetInfo, &glComplete_.handle));

  // create opengl object
  GL_CHECK(glGenSemaphoresEXT(1, &glReady_.glRef));
  GL_CHECK(glImportSemaphore(glReady_.glRef, GL_HANDLE_TYPE, glReady_.handle));

  GL_CHECK(glGenSemaphoresEXT(1, &glComplete_.glRef));
  GL_CHECK(glImportSemaphore(glComplete_.glRef, GL_HANDLE_TYPE, glComplete_.handle));
}

void VKGLInterop::createSharedMemory(VkDeviceMemory memory, VkDeviceSize allocationSize, bool dedicated) {
  VkMemoryGetHandleInfo memoryGetInfo{};
  memoryGetInfo.sType = VK_STRUCTURE_TYPE_MEMORY_GET_HANDLE_INFO;
  memoryGetInfo.memory = memory;
  memoryGetInfo.handleType = VK_EXTERNAL_MEMORY_HANDLE_TYPE;
  VK_CHECK(vkGetMemoryHandle(device_, &memoryGetInfo, &sharedMemory_.handle));

  sharedMemory_.vkRef = memory;
  sharedMemory_.allocationSize = allocationSize;

  // create opengl object
  GL_CHECK(glCreateMemoryObjectsEXT(1, &sharedMemory_.glRef));
  if (dedicated && glMemoryObjectParameterivEXT) {
    GLint dedicatedParam = GL_TRUE;
    GL_CHECK(glMemoryObjectParameterivEXT(sharedMemory_.glRef, GL_DEDICATED_MEMORY_OBJECT_EXT, &dedicatedParam));
  }
  GL_CHECK(glImportMemory(sharedMemory_.glRef, sharedMemory_.allocationSize, GL_HANDLE_TYPE, sharedMemory_.handle));
}

void VKGLInterop::setGLTexture2DStorage(GLuint texture, GLsizei levels, GLenum internalFormat, GLsizei width, GLsizei height) {
  sharedMemory_.glAttachedTexture = texture;
  GL_CHECK(glTextureStorageMem2DEXT(texture, levels, internalFormat, width, height, sharedMemory_.glRef, 0));
}

void VKGLInterop::waitGLReady() {
  if (!glReadySignaled_ || glReady_.glRef == 0 || sharedMemory_.glAttachedTexture == 0) {
    return;
  }
  glReadySignaled_ = false;
  GLenum srcLayout = GL_LAYOUT_COLOR_ATTACHMENT_EXT;
  GL_CHECK(glWaitSemaphoreEXT(glReady_.glRef, 0, nullptr, 1, &sharedMemory_.glAttachedTexture, &srcLayout));
}

void VKGLInterop::signalGLComplete() {
  if (glCompleteSignaled_ || glComplete_.glRef == 0 || sharedMemory_.glAttachedTexture == 0) {
    return;
  }
  glCompleteSignaled_ = true;
  GLenum dstLayout = GL_LAYOUT_SHADER_READ_ONLY_EXT;
  GL_CHECK(glSignalSemaphoreEXT(glComplete_.glRef, 0, nullptr, 1, &sharedMemory_.glAttachedTexture, &dstLayout));
  GL_CHECK(glFlush());
}

}
