/*
 * SoftGLRender
 * @author 	: keith@robot9.me
 *
 */

#pragma once

#include <glad/glad.h>
#include "Base/Logger.h"
#include "Render/OpenGL/OpenGLUtils.h"
#include "Render/OpenGL/ShaderProgramOpenGL.h"
#include "Render/Uniform.h"

namespace SoftGL {

class UniformBlockOpenGL : public UniformBlock {
 public:
  UniformBlockOpenGL(const std::string &name, int size) : UniformBlock(name, size) {
    GL_CHECK(glGenBuffers(1, &ubo_));
    GL_CHECK(glBindBuffer(GL_UNIFORM_BUFFER, ubo_));
    GL_CHECK(glBufferData(GL_UNIFORM_BUFFER, size, nullptr, GL_DYNAMIC_DRAW));
  }

  ~UniformBlockOpenGL() override {
    if (ubo_) {
      GL_CHECK(glDeleteBuffers(1, &ubo_));
      ubo_ = 0;
    }
  }

  int getLocation(ShaderProgram &program) override {
    GLuint idx = glGetUniformBlockIndex(static_cast<GLuint>(program.getId()), name.c_str());
    return (idx == GL_INVALID_INDEX) ? -1 : static_cast<int>(idx);
  }

  void bindProgram(ShaderProgram &program, int location) override {
    if (location < 0) {
      return;
    }
    auto *programGL = dynamic_cast<ShaderProgramOpenGL *>(&program);
    if (!programGL) {
      return;
    }
    int binding = programGL->nextUniformBlockBinding();
    GL_CHECK(glUniformBlockBinding(static_cast<GLuint>(programGL->getId()),
                                   static_cast<GLuint>(location),
                                   static_cast<GLuint>(binding)));
    GL_CHECK(glBindBufferBase(GL_UNIFORM_BUFFER, static_cast<GLuint>(binding), ubo_));
  }

  void setSubData(const void *data, int len, int offset) override {
    if (!ubo_ || !data || len <= 0 || offset < 0) {
      return;
    }
    GL_CHECK(glBindBuffer(GL_UNIFORM_BUFFER, ubo_));
    GL_CHECK(glBufferSubData(GL_UNIFORM_BUFFER, offset, len, data));
  }

  void setData(const void *data, int len) override {
    if (!ubo_ || !data || len <= 0) {
      return;
    }
    GL_CHECK(glBindBuffer(GL_UNIFORM_BUFFER, ubo_));
    if (len <= blockSize) {
      GL_CHECK(glBufferSubData(GL_UNIFORM_BUFFER, 0, len, data));
    } else {
      blockSize = len;
      GL_CHECK(glBufferData(GL_UNIFORM_BUFFER, len, data, GL_DYNAMIC_DRAW));
    }
  }

 private:
  GLuint ubo_ = 0;
};

class UniformSamplerOpenGL : public UniformSampler {
 public:
  explicit UniformSamplerOpenGL(const std::string &name, TextureType type, TextureFormat format)
      : UniformSampler(name, type, format) {}

  int getLocation(ShaderProgram &program) override {
    return glGetUniformLocation(static_cast<GLuint>(program.getId()), name.c_str());
  }

  void bindProgram(ShaderProgram &program, int location) override {
    if (location < 0 || !texTarget_) {
      return;
    }
    auto *programGL = dynamic_cast<ShaderProgramOpenGL *>(&program);
    if (!programGL) {
      return;
    }
    int binding = programGL->nextUniformSamplerBinding();
    GL_CHECK(glActiveTexture(GL_TEXTURE0 + binding));
    GL_CHECK(glBindTexture(texTarget_, texId_));
    GL_CHECK(glUniform1i(location, binding));
  }

  void setTexture(const std::shared_ptr<Texture> &tex) override {
    if (!tex) {
      return;
    }
    switch (tex->type) {
      case TextureType_2D:
        texTarget_ = GL_TEXTURE_2D;
        break;
      case TextureType_CUBE:
        texTarget_ = GL_TEXTURE_CUBE_MAP;
        break;
      default:
        LOGE("UniformSamplerOpenGL::setTexture error: unsupported texture type");
        return;
    }
    texId_ = static_cast<GLuint>(tex->getId());
  }

 private:
  GLenum texTarget_ = 0;
  GLuint texId_ = 0;
};

}
