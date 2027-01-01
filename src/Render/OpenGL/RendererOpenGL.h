/*
 * SoftGLRender
 * @author 	: keith@robot9.me
 *
 */

#pragma once

#include "Render/OpenGL/FramebufferOpenGL.h"
#include "Render/OpenGL/ShaderProgramOpenGL.h"
#include "Render/OpenGL/VertexOpenGL.h"
#include "Render/Renderer.h"

namespace SoftGL {

class RendererOpenGL : public Renderer {
 public:
  RendererType type() const override { return Renderer_OPENGL; }
  const RendererCaps &caps() const override { return caps_; }
  bool create() override;

  // resources
  std::shared_ptr<FrameBuffer> createFrameBuffer(bool offscreen) override;
  std::shared_ptr<Texture> createTexture(const TextureDesc &desc) override;
  std::shared_ptr<VertexArrayObject> createVertexArrayObject(const VertexArray &vertexArray) override;
  std::shared_ptr<ShaderProgram> createShaderProgram() override;
  std::shared_ptr<PipelineStates> createPipelineStates(const RenderStates &renderStates) override;
  std::shared_ptr<UniformBlock> createUniformBlock(const std::string &name, int size) override;
  std::shared_ptr<UniformSampler> createUniformSampler(const std::string &name, const TextureDesc &desc) override;

  // pipeline
  void beginRenderPass(const std::shared_ptr<FrameBuffer> &frameBuffer, const ClearStates &states) override;
  void setViewPort(int x, int y, int width, int height) override;
  void setVertexArrayObject(const std::shared_ptr<VertexArrayObject> &vao) override;
  void setShaderProgram(const std::shared_ptr<ShaderProgram> &program) override;
  void setShaderResources(const std::shared_ptr<ShaderResources> &resources) override;
  void setPipelineStates(const std::shared_ptr<PipelineStates> &states) override;
  void draw() override;
  void endRenderPass() override;
  void waitIdle() override;

 private:
  void applyRenderStates(const RenderStates &rs);

 private:
  RendererCaps caps_{};
  float maxLineWidth_ = 1.f;

  FrameBufferOpenGL *fbo_ = nullptr;
  VertexArrayObjectOpenGL *vao_ = nullptr;
  ShaderProgramOpenGL *shaderProgram_ = nullptr;
  const ShaderResources *shaderResources_ = nullptr;
  const PipelineStates *pipelineStates_ = nullptr;

  bool hasCachedState_ = false;
  RenderStates cachedState_{};
};

}
