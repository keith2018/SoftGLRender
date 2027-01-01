/*
 * SoftGLRender
 * @author 	: keith@robot9.me
 *
 */

#include "RendererOpenGL.h"
#include <algorithm>
#include "EnumsOpenGL.h"
#include "FramebufferOpenGL.h"
#include "ShaderProgramOpenGL.h"
#include "TextureOpenGL.h"
#include "UniformOpenGL.h"
#include "VertexOpenGL.h"

#define GL_STATE_SET(var, gl_state) \
  do {                              \
    if (var) {                      \
      GL_CHECK(glEnable(gl_state)); \
    } else {                        \
      GL_CHECK(glDisable(gl_state));\
    }                               \
  } while (0)

namespace SoftGL {

bool RendererOpenGL::create() {
  GLfloat lineRange[2] = {1.f, 1.f};
  glGetFloatv(GL_ALIASED_LINE_WIDTH_RANGE, lineRange);
  maxLineWidth_ = std::max(1.f, lineRange[1]);

  // OpenGL 3.3 Core uses [-1, 1] NDC depth without ARB_clip_control
  caps_.reverseZ = false;
  caps_.depthZeroToOne = false;
  caps_.wideLines = (maxLineWidth_ > 1.f);
  caps_.wireframe = true;
  return true;
}

// resources
std::shared_ptr<FrameBuffer> RendererOpenGL::createFrameBuffer(bool offscreen) {
  return std::make_shared<FrameBufferOpenGL>(offscreen);
}

std::shared_ptr<Texture> RendererOpenGL::createTexture(const TextureDesc &desc) {
  switch (desc.type) {
    case TextureType_2D:   return std::make_shared<Texture2DOpenGL>(desc);
    case TextureType_CUBE: return std::make_shared<TextureCubeOpenGL>(desc);
  }
  return nullptr;
}

std::shared_ptr<VertexArrayObject> RendererOpenGL::createVertexArrayObject(const VertexArray &vertexArray) {
  return std::make_shared<VertexArrayObjectOpenGL>(vertexArray);
}

std::shared_ptr<ShaderProgram> RendererOpenGL::createShaderProgram() {
  return std::make_shared<ShaderProgramOpenGL>();
}

std::shared_ptr<PipelineStates> RendererOpenGL::createPipelineStates(const RenderStates &renderStates) {
  return std::make_shared<PipelineStates>(renderStates);
}

std::shared_ptr<UniformBlock> RendererOpenGL::createUniformBlock(const std::string &name, int size) {
  return std::make_shared<UniformBlockOpenGL>(name, size);
}

std::shared_ptr<UniformSampler> RendererOpenGL::createUniformSampler(const std::string &name, const TextureDesc &desc) {
  return std::make_shared<UniformSamplerOpenGL>(name, desc.type, desc.format);
}

// pipeline
void RendererOpenGL::beginRenderPass(const std::shared_ptr<FrameBuffer> &frameBuffer, const ClearStates &states) {
  fbo_ = frameBuffer ? dynamic_cast<FrameBufferOpenGL *>(frameBuffer.get()) : nullptr;
  if (!fbo_) {
    return;
  }

  fbo_->bind();
  hasCachedState_ = false;

  GLbitfield clearBit = 0;
  if (states.colorFlag) {
    GL_CHECK(glClearColor(states.clearColor.r, states.clearColor.g, states.clearColor.b, states.clearColor.a));
    clearBit |= GL_COLOR_BUFFER_BIT;
  }
  if (states.depthFlag) {
    GL_CHECK(glDepthMask(GL_TRUE));
    GL_CHECK(glClearDepth(static_cast<GLdouble>(states.clearDepth)));
    clearBit |= GL_DEPTH_BUFFER_BIT;
  }
  if (clearBit != 0) {
    GL_CHECK(glClear(clearBit));
  }
}

void RendererOpenGL::setViewPort(int x, int y, int width, int height) {
  GL_CHECK(glViewport(x, y, width, height));
}

void RendererOpenGL::setVertexArrayObject(const std::shared_ptr<VertexArrayObject> &vao) {
  vao_ = vao ? dynamic_cast<VertexArrayObjectOpenGL *>(vao.get()) : nullptr;
}

void RendererOpenGL::setShaderProgram(const std::shared_ptr<ShaderProgram> &program) {
  shaderProgram_ = program ? dynamic_cast<ShaderProgramOpenGL *>(program.get()) : nullptr;
}

void RendererOpenGL::setShaderResources(const std::shared_ptr<ShaderResources> &resources) {
  shaderResources_ = resources.get();
}

void RendererOpenGL::setPipelineStates(const std::shared_ptr<PipelineStates> &states) {
  pipelineStates_ = states.get();
}

void RendererOpenGL::applyRenderStates(const RenderStates &rs) {
  if (!hasCachedState_ || rs.blend != cachedState_.blend) {
    GL_STATE_SET(rs.blend, GL_BLEND);
  }
  if (rs.blend) {
    GL_CHECK(glBlendEquationSeparate(OpenGL::cvtBlendFunction(rs.blendParams.blendFuncRgb),
                                     OpenGL::cvtBlendFunction(rs.blendParams.blendFuncAlpha)));
    GL_CHECK(glBlendFuncSeparate(OpenGL::cvtBlendFactor(rs.blendParams.blendSrcRgb),
                                 OpenGL::cvtBlendFactor(rs.blendParams.blendDstRgb),
                                 OpenGL::cvtBlendFactor(rs.blendParams.blendSrcAlpha),
                                 OpenGL::cvtBlendFactor(rs.blendParams.blendDstAlpha)));
  }

  if (!hasCachedState_ || rs.depthTest != cachedState_.depthTest) {
    GL_STATE_SET(rs.depthTest, GL_DEPTH_TEST);
  }
  if (!hasCachedState_ || rs.depthMask != cachedState_.depthMask) {
    GL_CHECK(glDepthMask(rs.depthMask ? GL_TRUE : GL_FALSE));
  }
  if (!hasCachedState_ || rs.depthFunc != cachedState_.depthFunc) {
    GL_CHECK(glDepthFunc(OpenGL::cvtDepthFunc(rs.depthFunc)));
  }

  if (!hasCachedState_ || rs.cullFace != cachedState_.cullFace) {
    GL_STATE_SET(rs.cullFace, GL_CULL_FACE);
  }
  if (!hasCachedState_ || rs.polygonMode != cachedState_.polygonMode) {
    GL_CHECK(glPolygonMode(GL_FRONT_AND_BACK, OpenGL::cvtPolygonMode(rs.polygonMode)));
  }

  float clampedWidth = glm::clamp(rs.lineWidth, 1.f, maxLineWidth_);
  if (!hasCachedState_ || clampedWidth != cachedState_.lineWidth) {
    GL_CHECK(glLineWidth(clampedWidth));
  }

  if (!hasCachedState_) {
    GL_CHECK(glEnable(GL_PROGRAM_POINT_SIZE));
  }

  cachedState_ = rs;
  cachedState_.lineWidth = clampedWidth;
  hasCachedState_ = true;
}

void RendererOpenGL::draw() {
  if (!fbo_ || !vao_ || !shaderProgram_ || !pipelineStates_) {
    return;
  }

  applyRenderStates(pipelineStates_->renderStates);
  vao_->bind();
  shaderProgram_->use();
  if (shaderResources_) {
    shaderProgram_->bindResources(*shaderResources_);
  }

  GLenum mode = OpenGL::cvtDrawMode(pipelineStates_->renderStates.primitiveType);
  GL_CHECK(glDrawElements(mode, static_cast<GLsizei>(vao_->getIndicesCnt()), GL_UNSIGNED_INT, nullptr));
}

void RendererOpenGL::endRenderPass() {
  GL_CHECK(glDisable(GL_BLEND));
  GL_CHECK(glDisable(GL_DEPTH_TEST));
  GL_CHECK(glDepthMask(GL_TRUE));
  GL_CHECK(glDisable(GL_CULL_FACE));
  GL_CHECK(glPolygonMode(GL_FRONT_AND_BACK, GL_FILL));
  GL_CHECK(glDisable(GL_PROGRAM_POINT_SIZE));

  hasCachedState_ = false;
  fbo_ = nullptr;
}

void RendererOpenGL::waitIdle() {
  GL_CHECK(glFinish());
}

}
