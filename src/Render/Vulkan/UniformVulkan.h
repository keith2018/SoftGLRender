/*
 * SoftGLRender
 * @author 	: keith@robot9.me
 *
 */

#pragma once

#include <cstdint>
#include <algorithm>
#include <cstring>
#include <vector>
#include "Base/Logger.h"
#include "Render/Uniform.h"
#include "ShaderProgramVulkan.h"
#include "TextureVulkan.h"
#include "VKContext.h"

namespace SoftGL {

// Holds a CPU-side mirror of the uniform block so partial setSubData() updates always stay
// coherent; on draw, slices a fresh aligned slot from the active frame's UniformArena.
class UniformBlockVulkan : public UniformBlock {
 public:
  UniformBlockVulkan(VKContext &ctx, const std::string &name, int size)
      : UniformBlock(name, size), vkCtx_(ctx) {
    data_.resize(static_cast<size_t>(std::max(0, size)), 0);
  }

  int getLocation(ShaderProgram &program) override {
    auto *programVulkan = dynamic_cast<ShaderProgramVulkan *>(&program);
    return programVulkan ? programVulkan->getUniformLocation(name) : -1;
  }

  void bindProgram(ShaderProgram &program, int location) override {
    auto *programVulkan = dynamic_cast<ShaderProgramVulkan *>(&program);
    if (!programVulkan || data_.empty()) {
      return;
    }

    UniformSlice slice = vkCtx_.allocateUniform(data_.size());
    std::memcpy(slice.mapped, data_.data(), data_.size());
    vmaFlushAllocation(vkCtx_.allocator(), slice.allocation, slice.offset, slice.range);

    VkDescriptorBufferInfo bufInfo{};
    bufInfo.buffer = slice.buffer;
    bufInfo.offset = slice.offset;
    bufInfo.range = slice.range;
    programVulkan->bindUniformBuffer(bufInfo, static_cast<uint32_t>(location));
  }

  void setSubData(const void *data, int len, int offset) override {
    if (!data || len <= 0 || offset < 0 || static_cast<size_t>(offset + len) > data_.size()) {
      return;
    }
    std::memcpy(data_.data() + offset, data, static_cast<size_t>(len));
  }

  void setData(const void *data, int len) override {
    setSubData(data, len, 0);
  }

 private:
  VKContext &vkCtx_;
  std::vector<uint8_t> data_;
};

class UniformSamplerVulkan : public UniformSampler {
 public:
  UniformSamplerVulkan(VKContext & /*ctx*/, const std::string &name, TextureType type, TextureFormat format)
      : UniformSampler(name, type, format) {
    descriptorImageInfo_.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
  }

  int getLocation(ShaderProgram &program) override {
    auto *programVulkan = dynamic_cast<ShaderProgramVulkan *>(&program);
    return programVulkan ? programVulkan->getUniformLocation(name) : -1;
  }

  void bindProgram(ShaderProgram &program, int location) override {
    auto *programVulkan = dynamic_cast<ShaderProgramVulkan *>(&program);
    if (!programVulkan || !texVulkan_) {
      return;
    }
    // Fetch live view & sampler (handles SamplerDesc updates cleanly)
    descriptorImageInfo_.imageView = texVulkan_->getSampleImageView();
    descriptorImageInfo_.sampler = texVulkan_->getSampler();
    programVulkan->bindUniformSampler(descriptorImageInfo_, static_cast<uint32_t>(location));
  }

  void setTexture(const std::shared_ptr<Texture> &tex) override {
    texVulkan_ = tex ? dynamic_cast<TextureVulkan *>(tex.get()) : nullptr;
  }

 private:
  TextureVulkan *texVulkan_ = nullptr;
  VkDescriptorImageInfo descriptorImageInfo_{};
};

}
