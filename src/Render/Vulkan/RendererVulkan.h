/*
 * SoftGLRender
 * @author 	: keith@robot9.me
 *
 */

#pragma once

#include <vector>
#include "Base/Platform.h"
#include "FramebufferVulkan.h"
#include "PipelineStatesVulkan.h"
#include "Render/Renderer.h"
#include "ShaderProgramVulkan.h"
#include "VertexVulkan.h"
#include "VulkanUtils.h"

namespace SoftGL {

class RendererVulkan : public Renderer {
 public:
  RendererType type() const override { return Renderer_Vulkan; }
  const RendererCaps &caps() const override { return caps_; }
  static bool isAvailable();
  bool create() override;
  void destroy() override;

  // resources
  std::shared_ptr<FrameBuffer> createFrameBuffer(bool offscreen) override;
  std::shared_ptr<Texture> createTexture(const TextureDesc &desc) override;
  std::shared_ptr<VertexArrayObject> createVertexArrayObject(const VertexArray &vertexArray) override;
  std::shared_ptr<ShaderProgram> createShaderProgram() override;
  std::shared_ptr<PipelineStates> createPipelineStates(const RenderStates &renderStates) override;
  std::shared_ptr<UniformBlock> createUniformBlock(const std::string &name, int size) override;
  std::shared_ptr<UniformSampler> createUniformSampler(const std::string &name, const TextureDesc &desc) override;

  // pipeline
  void beginFrame() override;
  void endFrame() override;
  void beginRenderPass(const std::shared_ptr<FrameBuffer> &frameBuffer, const ClearStates &states) override;
  void setViewPort(int x, int y, int width, int height) override;
  void setVertexArrayObject(const std::shared_ptr<VertexArrayObject> &vao) override;
  void setShaderProgram(const std::shared_ptr<ShaderProgram> &program) override;
  void setShaderResources(const std::shared_ptr<ShaderResources> &resources) override;
  void setPipelineStates(const std::shared_ptr<PipelineStates> &states) override;
  void draw() override;
  void endRenderPass() override;
  void waitIdle() override;

 public:
  inline VKContext &getVkCtx() { return vkCtx_; }

 private:
  RendererCaps caps_{};
  VKContext vkCtx_;

  bool inFrame_ = false;
  bool autoFrame_ = false;
  VkCommandBuffer drawCmd_ = VK_NULL_HANDLE;

  FrameBufferVulkan *fbo_ = nullptr;
  VertexArrayObjectVulkan *vao_ = nullptr;
  ShaderProgramVulkan *shaderProgram_ = nullptr;
  const ShaderResources *shaderResources_ = nullptr;
  PipelineStatesVulkan *pipelineStates_ = nullptr;

  VkViewport viewport_{};
  VkRect2D scissor_{};
  std::vector<VkClearValue> clearValues_;
  std::vector<VkSemaphore> semaphoresWait_;
  std::vector<VkSemaphore> semaphoresSignal_;
};

}
