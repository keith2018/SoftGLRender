/*
 * SoftGLRender
 * @author 	: keith@robot9.me
 *
 */

#pragma once

#include "Base/Buffer.h"
#include "Framebuffer.h"
#include "PipelineStates.h"
#include "ShaderProgram.h"
#include "Texture.h"
#include "Vertex.h"

namespace SoftGL {

enum RendererType {
  Renderer_SOFT,
  Renderer_OPENGL,
  Renderer_Vulkan,
};

struct RendererCaps {
  bool reverseZ = true;        // Whether [0, 1] depth & Reverse-Z are supported
  bool wideLines = true;       // Whether lineWidth > 1.0 is supported
  bool wireframe = true;       // Whether PolygonMode_LINE / POINT are supported
  bool depthZeroToOne = true;  // Whether clip-space Z is [0, w] (false for OpenGL [-w, w])
};

class Renderer {
 public:
  virtual ~Renderer() = default;

  virtual RendererType type() const = 0;
  virtual const RendererCaps &caps() const = 0;
  virtual bool create() { return true; }
  virtual void destroy() {}

  // Resources
  virtual std::shared_ptr<FrameBuffer> createFrameBuffer(bool offscreen) = 0;
  virtual std::shared_ptr<Texture> createTexture(const TextureDesc &desc) = 0;
  virtual std::shared_ptr<VertexArrayObject> createVertexArrayObject(const VertexArray &vertexArray) = 0;
  virtual std::shared_ptr<ShaderProgram> createShaderProgram() = 0;
  virtual std::shared_ptr<PipelineStates> createPipelineStates(const RenderStates &renderStates) = 0;
  virtual std::shared_ptr<UniformBlock> createUniformBlock(const std::string &name, int size) = 0;
  virtual std::shared_ptr<UniformSampler> createUniformSampler(const std::string &name, const TextureDesc &desc) = 0;

  // Frame & RenderPass lifecycle
  // All set*() bindings take effect on draw(), so call order among set*() is unrestricted.
  virtual void beginFrame() {}
  virtual void endFrame() {}
  virtual void beginRenderPass(const std::shared_ptr<FrameBuffer> &frameBuffer, const ClearStates &states) = 0;
  virtual void setViewPort(int x, int y, int width, int height) = 0;
  virtual void setVertexArrayObject(const std::shared_ptr<VertexArrayObject> &vao) = 0;
  virtual void setShaderProgram(const std::shared_ptr<ShaderProgram> &program) = 0;
  virtual void setShaderResources(const std::shared_ptr<ShaderResources> &resources) = 0;
  virtual void setPipelineStates(const std::shared_ptr<PipelineStates> &states) = 0;
  virtual void draw() = 0;
  virtual void endRenderPass() = 0;
  virtual void waitIdle() = 0;
};

}
