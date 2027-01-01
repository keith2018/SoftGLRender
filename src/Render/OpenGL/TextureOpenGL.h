/*
 * SoftGLRender
 * @author 	: keith@robot9.me
 *
 */

#pragma once

#include <cstdint>
#include <cassert>
#include <glad/glad.h>
#include "Render/OpenGL/EnumsOpenGL.h"
#include "Render/OpenGL/OpenGLUtils.h"
#include "Render/Texture.h"

namespace SoftGL {

struct TextureOpenGLDesc {
  GLint internalformat = GL_RGBA8;
  GLenum format = GL_RGBA;
  GLenum type = GL_UNSIGNED_BYTE;
};

class TextureOpenGL : public Texture {
 public:
  static TextureOpenGLDesc GetOpenGLDesc(TextureFormat format, uint32_t usage) {
    TextureOpenGLDesc ret{};
    switch (format) {
      case TextureFormat_RGBA8:
        ret.internalformat = GL_RGBA8;
        ret.format = GL_RGBA;
        ret.type = GL_UNSIGNED_BYTE;
        break;
      case TextureFormat_FLOAT32:
        if (usage & TextureUsage_AttachmentDepth) {
          ret.internalformat = GL_DEPTH_COMPONENT32F;
          ret.format = GL_DEPTH_COMPONENT;
          ret.type = GL_FLOAT;
        } else {
          ret.internalformat = GL_R32F;
          ret.format = GL_RED;
          ret.type = GL_FLOAT;
        }
        break;
    }
    return ret;
  }

  bool readPixels(uint32_t layer, uint32_t level, void *dst, size_t dstBytes) override {
    if (!dst || !texId_) {
      return false;
    }

    uint32_t levelWidth = getLevelWidth(level);
    uint32_t levelHeight = getLevelHeight(level);
    size_t needed = static_cast<size_t>(levelWidth) * levelHeight * getPixelByteSize();
    if (dstBytes < needed) {
      return false;
    }

    if (multiSample) {
      if (format == TextureFormat_FLOAT32) {
        return false;
      }
      // Resolve MSAA color texture into a temporary 2D texture before reading back
      GLint prevFbo = 0;
      GL_CHECK(glGetIntegerv(GL_FRAMEBUFFER_BINDING, &prevFbo));

      GLuint fboSrc = 0, fboDst = 0, resolveTex = 0;
      GL_CHECK(glGenFramebuffers(1, &fboSrc));
      GL_CHECK(glGenFramebuffers(1, &fboDst));
      GL_CHECK(glGenTextures(1, &resolveTex));

      GL_CHECK(glBindTexture(GL_TEXTURE_2D, resolveTex));
      GL_CHECK(glTexImage2D(GL_TEXTURE_2D, 0, glDesc_.internalformat,
                            static_cast<GLsizei>(levelWidth), static_cast<GLsizei>(levelHeight),
                            0, glDesc_.format, glDesc_.type, nullptr));

      GL_CHECK(glBindFramebuffer(GL_READ_FRAMEBUFFER, fboSrc));
      GL_CHECK(glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                                      GL_TEXTURE_2D_MULTISAMPLE, texId_, 0));

      GL_CHECK(glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fboDst));
      GL_CHECK(glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                                      GL_TEXTURE_2D, resolveTex, 0));

      GL_CHECK(glBlitFramebuffer(0, 0, static_cast<GLint>(levelWidth), static_cast<GLint>(levelHeight),
                                 0, 0, static_cast<GLint>(levelWidth), static_cast<GLint>(levelHeight),
                                 GL_COLOR_BUFFER_BIT, GL_NEAREST));

      GL_CHECK(glBindFramebuffer(GL_READ_FRAMEBUFFER, fboDst));
      GLint prevPack = 4;
      GL_CHECK(glGetIntegerv(GL_PACK_ALIGNMENT, &prevPack));
      GL_CHECK(glPixelStorei(GL_PACK_ALIGNMENT, 1));
      GL_CHECK(glReadPixels(0, 0, static_cast<GLsizei>(levelWidth), static_cast<GLsizei>(levelHeight),
                            glDesc_.format, glDesc_.type, dst));
      GL_CHECK(glPixelStorei(GL_PACK_ALIGNMENT, prevPack));

      GL_CHECK(glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(prevFbo)));
      GL_CHECK(glDeleteTextures(1, &resolveTex));
      GL_CHECK(glDeleteFramebuffers(1, &fboSrc));
      GL_CHECK(glDeleteFramebuffers(1, &fboDst));
      return true;
    }

    GLint prevFbo = 0;
    GL_CHECK(glGetIntegerv(GL_FRAMEBUFFER_BINDING, &prevFbo));

    GLuint fbo = 0;
    GL_CHECK(glGenFramebuffers(1, &fbo));
    GL_CHECK(glBindFramebuffer(GL_FRAMEBUFFER, fbo));

    GLenum attachment = (usage & TextureUsage_AttachmentDepth) ? GL_DEPTH_ATTACHMENT : GL_COLOR_ATTACHMENT0;
    GLenum target = (type == TextureType_CUBE) ? OpenGL::cvtCubeFace(static_cast<CubeMapFace>(layer)) : GL_TEXTURE_2D;
    GL_CHECK(glFramebufferTexture2D(GL_FRAMEBUFFER, attachment, target, texId_, static_cast<GLint>(level)));

    GLint prevPack = 4;
    GL_CHECK(glGetIntegerv(GL_PACK_ALIGNMENT, &prevPack));
    GL_CHECK(glPixelStorei(GL_PACK_ALIGNMENT, 1));
    GL_CHECK(glReadPixels(0, 0, static_cast<GLsizei>(levelWidth), static_cast<GLsizei>(levelHeight),
                          glDesc_.format, glDesc_.type, dst));
    GL_CHECK(glPixelStorei(GL_PACK_ALIGNMENT, prevPack));

    GL_CHECK(glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(prevFbo)));
    GL_CHECK(glDeleteFramebuffers(1, &fbo));
    return true;
  }

 protected:
  GLuint texId_ = 0;
  TextureOpenGLDesc glDesc_{};
};

class Texture2DOpenGL : public TextureOpenGL {
 public:
  explicit Texture2DOpenGL(const TextureDesc &desc) {
    assert(desc.type == TextureType_2D);

    width = desc.width;
    height = desc.height;
    type = TextureType_2D;
    format = desc.format;
    usage = desc.usage;
    useMipmaps = desc.useMipmaps;
    multiSample = desc.multiSample;
    tag = desc.tag;
    target_ = multiSample ? GL_TEXTURE_2D_MULTISAMPLE : GL_TEXTURE_2D;

    glDesc_ = GetOpenGLDesc(format, usage);
    GL_CHECK(glGenTextures(1, &texId_));
  }

  ~Texture2DOpenGL() override {
    if (texId_) {
      GL_CHECK(glDeleteTextures(1, &texId_));
      texId_ = 0;
    }
  }

  int getId() const override {
    return static_cast<int>(texId_);
  }

  void setSamplerDesc(const SamplerDesc &sampler) override {
    if (multiSample) {
      return;
    }

    GL_CHECK(glBindTexture(target_, texId_));
    GL_CHECK(glTexParameteri(target_, GL_TEXTURE_WRAP_S, OpenGL::cvtWrap(sampler.wrapS)));
    GL_CHECK(glTexParameteri(target_, GL_TEXTURE_WRAP_T, OpenGL::cvtWrap(sampler.wrapT)));
    GL_CHECK(glTexParameteri(target_, GL_TEXTURE_MIN_FILTER, OpenGL::cvtFilter(sampler.filterMin)));
    GL_CHECK(glTexParameteri(target_, GL_TEXTURE_MAG_FILTER, OpenGL::cvtFilter(sampler.filterMag)));

    glm::vec4 borderColor = OpenGL::cvtBorderColor(sampler.borderColor);
    GL_CHECK(glTexParameterfv(target_, GL_TEXTURE_BORDER_COLOR, &borderColor[0]));
  }

  void setImageData(const std::vector<std::shared_ptr<Buffer<RGBA>>> &buffers) override {
    if (multiSample || format != TextureFormat_RGBA8 || buffers.empty() || !buffers[0]) {
      LOGE("Texture2DOpenGL::setImageData(RGBA) invalid arguments");
      return;
    }
    uploadData(buffers[0]->getWidth(), buffers[0]->getHeight(), buffers[0]->getRawDataPtr());
  }

  void setImageData(const std::vector<std::shared_ptr<Buffer<float>>> &buffers) override {
    if (multiSample || format != TextureFormat_FLOAT32 || buffers.empty() || !buffers[0]) {
      LOGE("Texture2DOpenGL::setImageData(float) invalid arguments");
      return;
    }
    uploadData(buffers[0]->getWidth(), buffers[0]->getHeight(), buffers[0]->getRawDataPtr());
  }

  void initImageData() override {
    GL_CHECK(glBindTexture(target_, texId_));
    if (multiSample) {
      GL_CHECK(glTexImage2DMultisample(target_, 4, glDesc_.internalformat, width, height, GL_TRUE));
    } else {
      GL_CHECK(glTexImage2D(target_, 0, glDesc_.internalformat, width, height, 0,
                            glDesc_.format, glDesc_.type, nullptr));
      if (useMipmaps) {
        GL_CHECK(glGenerateMipmap(target_));
      }
    }
  }

 private:
  void uploadData(size_t w, size_t h, const void *data) {
    if (width != static_cast<int>(w) || height != static_cast<int>(h)) {
      LOGE("Texture2DOpenGL::setImageData error: size not match");
      return;
    }
    GL_CHECK(glBindTexture(target_, texId_));
    GL_CHECK(glTexImage2D(target_, 0, glDesc_.internalformat, width, height, 0,
                          glDesc_.format, glDesc_.type, data));
    if (useMipmaps) {
      GL_CHECK(glGenerateMipmap(target_));
    }
  }

 private:
  GLenum target_ = GL_TEXTURE_2D;
};

class TextureCubeOpenGL : public TextureOpenGL {
 public:
  explicit TextureCubeOpenGL(const TextureDesc &desc) {
    assert(desc.type == TextureType_CUBE);

    width = desc.width;
    height = desc.height;
    type = TextureType_CUBE;
    format = desc.format;
    usage = desc.usage;
    useMipmaps = desc.useMipmaps;
    multiSample = desc.multiSample;
    tag = desc.tag;

    glDesc_ = GetOpenGLDesc(format, usage);
    GL_CHECK(glGenTextures(1, &texId_));
  }

  ~TextureCubeOpenGL() override {
    if (texId_) {
      GL_CHECK(glDeleteTextures(1, &texId_));
      texId_ = 0;
    }
  }

  int getId() const override {
    return static_cast<int>(texId_);
  }

  void setSamplerDesc(const SamplerDesc &sampler) override {
    if (multiSample) {
      return;
    }

    GL_CHECK(glBindTexture(GL_TEXTURE_CUBE_MAP, texId_));
    GL_CHECK(glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_S, OpenGL::cvtWrap(sampler.wrapS)));
    GL_CHECK(glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_T, OpenGL::cvtWrap(sampler.wrapT)));
    GL_CHECK(glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_R, OpenGL::cvtWrap(sampler.wrapR)));
    GL_CHECK(glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, OpenGL::cvtFilter(sampler.filterMin)));
    GL_CHECK(glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, OpenGL::cvtFilter(sampler.filterMag)));

    glm::vec4 borderColor = OpenGL::cvtBorderColor(sampler.borderColor);
    GL_CHECK(glTexParameterfv(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_BORDER_COLOR, &borderColor[0]));
  }

  void setImageData(const std::vector<std::shared_ptr<Buffer<RGBA>>> &buffers) override {
    if (multiSample || format != TextureFormat_RGBA8 || buffers.size() < 6 || !buffers[0]) {
      LOGE("TextureCubeOpenGL::setImageData(RGBA) invalid arguments");
      return;
    }
    if (width != static_cast<int>(buffers[0]->getWidth()) || height != static_cast<int>(buffers[0]->getHeight())) {
      LOGE("TextureCubeOpenGL::setImageData error: size not match");
      return;
    }
    GL_CHECK(glBindTexture(GL_TEXTURE_CUBE_MAP, texId_));
    for (int i = 0; i < 6; i++) {
      GL_CHECK(glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + i, 0, glDesc_.internalformat, width, height, 0,
                            glDesc_.format, glDesc_.type, buffers[i]->getRawDataPtr()));
    }
    if (useMipmaps) {
      GL_CHECK(glGenerateMipmap(GL_TEXTURE_CUBE_MAP));
    }
  }

  void setImageData(const std::vector<std::shared_ptr<Buffer<float>>> &buffers) override {
    if (multiSample || format != TextureFormat_FLOAT32 || buffers.size() < 6 || !buffers[0]) {
      LOGE("TextureCubeOpenGL::setImageData(float) invalid arguments");
      return;
    }
    if (width != static_cast<int>(buffers[0]->getWidth()) || height != static_cast<int>(buffers[0]->getHeight())) {
      LOGE("TextureCubeOpenGL::setImageData error: size not match");
      return;
    }
    GL_CHECK(glBindTexture(GL_TEXTURE_CUBE_MAP, texId_));
    for (int i = 0; i < 6; i++) {
      GL_CHECK(glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + i, 0, glDesc_.internalformat, width, height, 0,
                            glDesc_.format, glDesc_.type, buffers[i]->getRawDataPtr()));
    }
    if (useMipmaps) {
      GL_CHECK(glGenerateMipmap(GL_TEXTURE_CUBE_MAP));
    }
  }

  void initImageData() override {
    GL_CHECK(glBindTexture(GL_TEXTURE_CUBE_MAP, texId_));
    for (int i = 0; i < 6; i++) {
      GL_CHECK(glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + i, 0, glDesc_.internalformat, width, height, 0,
                            glDesc_.format, glDesc_.type, nullptr));
    }
    if (useMipmaps) {
      GL_CHECK(glGenerateMipmap(GL_TEXTURE_CUBE_MAP));
    }
  }
};

}
