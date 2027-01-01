/*
 * SoftGLRender
 * @author 	: keith@robot9.me
 *
 */

#pragma once

#include <cstdint>
#include <algorithm>
#include <deque>
#include <unordered_map>
#include <vector>
#include "Base/FileUtils.h"
#include "Base/UUID.h"
#include "Render/ShaderProgram.h"
#include "SPIRV/SpvCompiler.h"
#include "VKContext.h"
#include "VulkanUtils.h"

namespace SoftGL {

struct UniformInfoVulkan {
  ShaderUniformType type = UniformType_Unknown;
  uint32_t binding = 0;
  VkShaderStageFlags stageFlags = 0;
};

class ShaderProgramVulkan : public ShaderProgram {
 public:
  explicit ShaderProgramVulkan(VKContext &ctx) : vkCtx_(ctx) {
    device_ = ctx.device();
    glslHeader_ = "#version 450\n";
  }

  ~ShaderProgramVulkan() override {
    if (vertexShader_ != VK_NULL_HANDLE) {
      vkDestroyShaderModule(device_, vertexShader_, nullptr);
    }
    if (fragmentShader_ != VK_NULL_HANDLE) {
      vkDestroyShaderModule(device_, fragmentShader_, nullptr);
    }
    for (auto setLayout : descriptorSetLayouts_) {
      vkDestroyDescriptorSetLayout(device_, setLayout, nullptr);
    }
  }

  int getId() const override { return uuid_.get(); }

  void addDefine(const std::string &def) override {
    if (!def.empty()) {
      glslDefines_.emplace_back("#define " + def + " \n");
    }
  }

  bool compileAndLinkFile(const std::string &vsPath, const std::string &fsPath) {
    return compileAndLink(FileUtils::readText(vsPath), FileUtils::readText(fsPath));
  }

  bool compileAndLink(const std::string &vsSource, const std::string &fsSource) {
    std::sort(glslDefines_.begin(), glslDefines_.end());
    std::string definesStr;
    for (const auto &str : glslDefines_) {
      definesStr += str;
    }

    std::string vsStr = glslHeader_ + definesStr + vsSource;
    std::string fsStr = glslHeader_ + definesStr + fsSource;

    auto vsData = SpvCompiler::compileVertexShader(vsStr.c_str());
    if (vsData.spvCodes.empty()) {
      LOGE("compile vertex shader failed");
      return false;
    }

    auto fsData = SpvCompiler::compileFragmentShader(fsStr.c_str());
    if (fsData.spvCodes.empty()) {
      LOGE("compile fragment shader failed");
      return false;
    }

    createShaderModule(vertexShader_, vsData.spvCodes.data(), vsData.spvCodes.size() * sizeof(uint32_t));
    createShaderModule(fragmentShader_, fsData.spvCodes.data(), fsData.spvCodes.size() * sizeof(uint32_t));
    createShaderStages();
    createDescriptorSetLayouts(vsData.uniformsDesc, fsData.uniformsDesc);
    return true;
  }

  inline const std::vector<VkPipelineShaderStageCreateInfo> &getShaderStages() const { return shaderStages_; }
  inline const std::vector<VkDescriptorSetLayout> &getDescriptorSetLayouts() const { return descriptorSetLayouts_; }

  inline int getUniformLocation(const std::string &name) const {
    auto it = uniformsInfo_.find(name);
    return (it != uniformsInfo_.end()) ? static_cast<int>(it->second.binding) : -1;
  }

  // Allocate a transient descriptor set from the active frame's pool and populate it from resources
  VkDescriptorSet buildDescriptorSet(const ShaderResources &resources) {
    currDescriptorSet_ = vkCtx_.allocateDescriptorSet(descriptorSetLayouts_[0]);
    writeDescriptorSets_.clear();
    pendingBufferInfos_.clear();
    pendingImageInfos_.clear();

    bindResources(resources);

    if (!writeDescriptorSets_.empty()) {
      vkUpdateDescriptorSets(device_, static_cast<uint32_t>(writeDescriptorSets_.size()),
                             writeDescriptorSets_.data(), 0, nullptr);
    }
    return currDescriptorSet_;
  }

  void bindUniformBuffer(const VkDescriptorBufferInfo &info, uint32_t binding) {
    pendingBufferInfos_.push_back(info);
    VkWriteDescriptorSet write{};
    write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    write.dstSet = currDescriptorSet_;
    write.dstBinding = binding;
    write.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    write.descriptorCount = 1;
    write.pBufferInfo = &pendingBufferInfos_.back();
    writeDescriptorSets_.push_back(write);
  }

  void bindUniformSampler(const VkDescriptorImageInfo &info, uint32_t binding) {
    pendingImageInfos_.push_back(info);
    VkWriteDescriptorSet write{};
    write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    write.dstSet = currDescriptorSet_;
    write.dstBinding = binding;
    write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    write.descriptorCount = 1;
    write.pImageInfo = &pendingImageInfos_.back();
    writeDescriptorSets_.push_back(write);
  }

 private:
  void createDescriptorSetLayouts(const std::unordered_map<std::string, ShaderUniformDesc> &vsUniforms,
                                  const std::unordered_map<std::string, ShaderUniformDesc> &fsUniforms) {
    for (const auto &kv : vsUniforms) {
      uniformsInfo_[kv.first].type = kv.second.type;
      uniformsInfo_[kv.first].stageFlags |= VK_SHADER_STAGE_VERTEX_BIT;
      uniformsInfo_[kv.first].binding = kv.second.binding;
    }
    for (const auto &kv : fsUniforms) {
      uniformsInfo_[kv.first].type = kv.second.type;
      uniformsInfo_[kv.first].stageFlags |= VK_SHADER_STAGE_FRAGMENT_BIT;
      uniformsInfo_[kv.first].binding = kv.second.binding;
    }

    std::vector<VkDescriptorSetLayoutBinding> bindings;
    bindings.reserve(uniformsInfo_.size());
    for (const auto &kv : uniformsInfo_) {
      VkDescriptorSetLayoutBinding b{};
      b.binding = kv.second.binding;
      b.descriptorCount = 1;
      b.descriptorType = (kv.second.type == UniformType_Block)
                             ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER
                             : VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
      b.stageFlags = kv.second.stageFlags;
      bindings.push_back(b);
    }

    VkDescriptorSetLayoutCreateInfo layoutInfo{};
    layoutInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    layoutInfo.bindingCount = static_cast<uint32_t>(bindings.size());
    layoutInfo.pBindings = bindings.data();

    descriptorSetLayouts_.resize(1);
    VK_CHECK(vkCreateDescriptorSetLayout(device_, &layoutInfo, nullptr, &descriptorSetLayouts_[0]));
  }

  void createShaderStages() {
    shaderStages_.resize(2);
    shaderStages_[0] = {};
    shaderStages_[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    shaderStages_[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    shaderStages_[0].module = vertexShader_;
    shaderStages_[0].pName = "main";

    shaderStages_[1] = {};
    shaderStages_[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    shaderStages_[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    shaderStages_[1].module = fragmentShader_;
    shaderStages_[1].pName = "main";
  }

  void createShaderModule(VkShaderModule &shaderModule, const uint32_t *spvCode, size_t codeSize) const {
    VkShaderModuleCreateInfo createInfo{};
    createInfo.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
    createInfo.codeSize = codeSize;
    createInfo.pCode = spvCode;
    VK_CHECK(vkCreateShaderModule(device_, &createInfo, nullptr, &shaderModule));
  }

 private:
  UUID<ShaderProgramVulkan> uuid_;
  VKContext &vkCtx_;
  VkDevice device_ = VK_NULL_HANDLE;

  std::string glslHeader_;
  std::vector<std::string> glslDefines_;

  VkShaderModule vertexShader_ = VK_NULL_HANDLE;
  VkShaderModule fragmentShader_ = VK_NULL_HANDLE;
  std::vector<VkPipelineShaderStageCreateInfo> shaderStages_;
  std::unordered_map<std::string, UniformInfoVulkan> uniformsInfo_;
  std::vector<VkDescriptorSetLayout> descriptorSetLayouts_;

  // Scratch storage used only during buildDescriptorSet()
  VkDescriptorSet currDescriptorSet_ = VK_NULL_HANDLE;
  std::vector<VkWriteDescriptorSet> writeDescriptorSets_;
  std::deque<VkDescriptorBufferInfo> pendingBufferInfos_;
  std::deque<VkDescriptorImageInfo> pendingImageInfos_;
};

}
