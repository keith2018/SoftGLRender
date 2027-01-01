/*
 * SoftGLRender
 * @author 	: keith@robot9.me
 *
 */

#pragma once

#include <cstdint>
#include <algorithm>
#include <cstring>
#include "Base/Logger.h"
#include "Render/Uniform.h"
#include "Render/Software/ShaderProgramSoft.h"

namespace SoftGL {

class UniformBlockSoft : public UniformBlock {
 public:
  UniformBlockSoft(const std::string &name, int size) : UniformBlock(name, size) {
    buffer_.resize(static_cast<size_t>(std::max(0, size)), 0);
  }

  int getLocation(ShaderProgram &program) override {
    auto *programSoft = dynamic_cast<ShaderProgramSoft *>(&program);
    return programSoft ? programSoft->getUniformLocation(name) : -1;
  }

  void bindProgram(ShaderProgram &program, int location) override {
    auto *programSoft = dynamic_cast<ShaderProgramSoft *>(&program);
    if (programSoft) {
      programSoft->bindUniformBlockBuffer(buffer_.data(), buffer_.size(), location);
    }
  }

  void setSubData(const void *data, int len, int offset) override {
    if (!data || len <= 0 || offset < 0 || static_cast<size_t>(offset + len) > buffer_.size()) {
      return;
    }
    std::memcpy(buffer_.data() + offset, data, static_cast<size_t>(len));
  }

  void setData(const void *data, int len) override {
    setSubData(data, len, 0);
  }

 private:
  std::vector<uint8_t> buffer_;
};

class UniformSamplerSoft : public UniformSampler {
 public:
  explicit UniformSamplerSoft(const std::string &name, TextureType type, TextureFormat format)
      : UniformSampler(name, type, format) {
    switch (type) {
      case TextureType_2D:
        if (format == TextureFormat_RGBA8) {
          sampler_ = std::make_shared<Sampler2DSoft<RGBA>>();
        } else if (format == TextureFormat_FLOAT32) {
          sampler_ = std::make_shared<Sampler2DSoft<float>>();
        }
        break;
      case TextureType_CUBE:
        if (format == TextureFormat_RGBA8) {
          sampler_ = std::make_shared<SamplerCubeSoft<RGBA>>();
        } else if (format == TextureFormat_FLOAT32) {
          sampler_ = std::make_shared<SamplerCubeSoft<float>>();
        }
        break;
      default:
        break;
    }
  }

  int getLocation(ShaderProgram &program) override {
    auto *programSoft = dynamic_cast<ShaderProgramSoft *>(&program);
    return programSoft ? programSoft->getUniformLocation(name) : -1;
  }

  void bindProgram(ShaderProgram &program, int location) override {
    auto *programSoft = dynamic_cast<ShaderProgramSoft *>(&program);
    if (programSoft) {
      programSoft->bindUniformSampler(sampler_, location);
    }
  }

  void setTexture(const std::shared_ptr<Texture> &tex) override {
    if (sampler_ && tex) {
      sampler_->setTexture(tex);
    }
  }

 private:
  std::shared_ptr<SamplerSoft> sampler_;
};

}
