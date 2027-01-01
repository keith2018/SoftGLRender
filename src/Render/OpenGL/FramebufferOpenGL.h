/*
 * SoftGLRender
 * @author 	: keith@robot9.me
 *
 */

#pragma once

#include <cstdint>
#include <glad/glad.h>
#include "Render/Framebuffer.h"
#include "Render/OpenGL/OpenGLUtils.h"
#include "Render/OpenGL/TextureOpenGL.h"

namespace SoftGL {

class FrameBufferOpenGL : public FrameBuffer {
 public:
  explicit FrameBufferOpenGL(bool offscreen) : FrameBuffer(offscreen) {
    GL_CHECK(glGenFramebuffers(1, &fbo_));
  }

  ~FrameBufferOpenGL() override {
    if (fbo_) {
      GL_CHECK(glDeleteFramebuffers(1, &fbo_));
      fbo_ = 0;
    }
  }

  int getId() const override {
    return static_cast<int>(fbo_);
  }

  bool isValid() override {
    if (!fbo_) {
      return false;
    }

    GL_CHECK(glBindFramebuffer(GL_FRAMEBUFFER, fbo_));
    GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    if (status != GL_FRAMEBUFFER_COMPLETE) {
      LOGE("glCheckFramebufferStatus: 0x%x", status);
      return false;
    }
    return true;
  }

  void setColorAttachment(const std::shared_ptr<Texture> &color, int level) override {
    if (color == colorAttachment_.tex && static_cast<uint32_t>(level) == colorAttachment_.level) {
      return;
    }

    FrameBuffer::setColorAttachment(color, level);
    GL_CHECK(glBindFramebuffer(GL_FRAMEBUFFER, fbo_));
    if (color) {
      GL_CHECK(glFramebufferTexture2D(GL_FRAMEBUFFER,
                                      GL_COLOR_ATTACHMENT0,
                                      color->multiSample ? GL_TEXTURE_2D_MULTISAMPLE : GL_TEXTURE_2D,
                                      static_cast<GLuint>(color->getId()),
                                      level));
    } else {
      GL_CHECK(glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, 0, 0));
    }
  }

  void setColorAttachment(const std::shared_ptr<Texture> &color, CubeMapFace face, int level) override {
    if (color == colorAttachment_.tex &&
        static_cast<uint32_t>(face) == colorAttachment_.layer &&
        static_cast<uint32_t>(level) == colorAttachment_.level) {
      return;
    }

    FrameBuffer::setColorAttachment(color, face, level);
    GL_CHECK(glBindFramebuffer(GL_FRAMEBUFFER, fbo_));
    if (color) {
      GL_CHECK(glFramebufferTexture2D(GL_FRAMEBUFFER,
                                      GL_COLOR_ATTACHMENT0,
                                      OpenGL::cvtCubeFace(face),
                                      static_cast<GLuint>(color->getId()),
                                      level));
    } else {
      GL_CHECK(glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, 0, 0));
    }
  }

  void setDepthAttachment(const std::shared_ptr<Texture> &depth) override {
    if (depth == depthAttachment_.tex) {
      return;
    }

    FrameBuffer::setDepthAttachment(depth);
    GL_CHECK(glBindFramebuffer(GL_FRAMEBUFFER, fbo_));
    if (depth) {
      GL_CHECK(glFramebufferTexture2D(GL_FRAMEBUFFER,
                                      GL_DEPTH_ATTACHMENT,
                                      depth->multiSample ? GL_TEXTURE_2D_MULTISAMPLE : GL_TEXTURE_2D,
                                      static_cast<GLuint>(depth->getId()),
                                      0));
    } else {
      GL_CHECK(glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, 0, 0));
    }
  }

  void bind() const {
    GL_CHECK(glBindFramebuffer(GL_FRAMEBUFFER, fbo_));
  }

 private:
  GLuint fbo_ = 0;
};

}
