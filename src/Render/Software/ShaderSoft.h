/*
 * SoftGLRender
 * @author 	: keith@robot9.me
 *
 */

#pragma once

#include <cstdint>
#include "SamplerSoft.h"

namespace SoftGL {

class PixelQuadContext;
constexpr float PI = 3.14159265359f;

class UniformDesc {
 public:
  UniformDesc(const char *name, int offset)
      : name(name), offset(offset) {};

 public:
  std::string name;
  int offset;
};

struct DerivativeContext {
  float *p0 = nullptr;
  float *p1 = nullptr;
  float *p2 = nullptr;
  float *p3 = nullptr;
};

struct ShaderBuiltin {
  // vertex shader output
  glm::vec4 Position = glm::vec4{0.f};
  float PointSize = 1.f;

  // fragment shader input
  glm::vec4 FragCoord;
  bool FrontFacing;

  // fragment shader output
  glm::vec4 FragColor;
  bool discard = false;

  // derivative
  DerivativeContext dfCtx;
};

class ShaderSoft {
 public:
  virtual ~ShaderSoft() = default;
  virtual void shaderMain() = 0;

  // Optional 2x2 quad-wide fragment shading entry point for SIMD texture sampling.
  virtual bool supportsQuadShading() const { return false; }
  virtual void shaderMainQuad(void *const varyings[4],
                              const glm::vec4 fragCoords[4],
                              bool frontFacing,
                              uint8_t activeMask,
                              glm::vec4 outColors[4],
                              bool outDiscard[4]) {}

  virtual void bindDefines(void *ptr) = 0;
  virtual void bindBuiltin(void *ptr) = 0;
  virtual void bindShaderAttributes(void *ptr) = 0;
  virtual void bindShaderUniforms(void *ptr) = 0;
  virtual void bindShaderVaryings(void *ptr) = 0;

  virtual size_t getShaderUniformsSize() = 0;
  virtual size_t getShaderVaryingsSize() = 0;

  virtual std::vector<std::string> &getDefines() = 0;
  virtual std::vector<UniformDesc> &getUniformsDesc() = 0;

  virtual std::shared_ptr<ShaderSoft> clone() = 0;

 public:
  static inline glm::ivec2 textureSize(Sampler2DSoft<RGBA> *sampler, int lod) {
    auto &buffer = sampler->getTexture()->getImage().getBuffer(lod);
    return {buffer->width, buffer->height};
  }

  static inline glm::ivec2 textureSize(Sampler2DSoft<float> *sampler, int lod) {
    auto &buffer = sampler->getTexture()->getImage().getBuffer(lod);
    return {buffer->width, buffer->height};
  }

  inline glm::vec4 texture(Sampler2DSoft<RGBA> *sampler, glm::vec2 coord) const {
    float lod = 0.f;
    if (sampler->useMipmaps() && gl != nullptr && gl->dfCtx.p0 != nullptr) {
      lod = computeQuadLod2D(sampler);
    }
    return sampler->texture2DLodFloat4(coord, lod);
  }

  static inline float texture(Sampler2DSoft<float> *sampler, glm::vec2 coord) {
    return sampler->texture2D(coord);
  }

  static inline glm::vec4 texture(SamplerCubeSoft<RGBA> *sampler, glm::vec3 coord) {
    return sampler->textureCubeFloat4(coord);
  }

  static inline glm::vec4 textureLod(Sampler2DSoft<RGBA> *sampler, glm::vec2 coord, float lod = 0.f) {
    return sampler->texture2DLodFloat4(coord, lod);
  }

  static inline glm::vec4 textureLod(SamplerCubeSoft<RGBA> *sampler, glm::vec3 coord, float lod = 0.f) {
    return sampler->textureCubeLodFloat4(coord, lod);
  }

  static inline glm::vec4 textureLodOffset(Sampler2DSoft<RGBA> *sampler,
                                           glm::vec2 coord,
                                           float lod,
                                           glm::ivec2 offset) {
    return sampler->texture2DLodFloat4(coord, lod, offset);
  }

 public:
  ShaderBuiltin *gl = nullptr;
  size_t texCoordOffset = 0;

  inline float computeQuadLod2D(const Sampler2DSoft<RGBA> *sampler) const {
    const auto &dfCtx = gl->dfCtx;
    const auto *uv0 = reinterpret_cast<const glm::vec2 *>(reinterpret_cast<const uint8_t *>(dfCtx.p0) + texCoordOffset);
    const auto *uv1 = reinterpret_cast<const glm::vec2 *>(reinterpret_cast<const uint8_t *>(dfCtx.p1) + texCoordOffset);
    const auto *uv2 = reinterpret_cast<const glm::vec2 *>(reinterpret_cast<const uint8_t *>(dfCtx.p2) + texCoordOffset);
    return BaseSampler<RGBA>::computeLod2D(*uv0, *uv1, *uv2, sampler->width(), sampler->height());
  }

  virtual void prepareExecMain() {
    texCoordOffset = getSamplerDerivativeOffset(nullptr);
  }

  virtual size_t getSamplerDerivativeOffset(BaseSampler<RGBA> *sampler) const {
    return 0;
  }

  int getUniformLocation(const std::string &name) {
    auto &desc = getUniformsDesc();
    for (int i = 0; i < (int) desc.size(); i++) {
      if (desc[i].name == name) {
        return i;
      }
    }
    return -1;
  }

  int GetUniformOffset(int loc) {
    auto &desc = getUniformsDesc();
    if (loc < 0 || loc >= (int) desc.size()) {
      return -1;
    }
    return desc[loc].offset;
  }
};

#define CREATE_SHADER_OVERRIDE                          \
  ShaderDefines *def = nullptr;                         \
  ShaderAttributes *a = nullptr;                        \
  ShaderUniforms *u = nullptr;                          \
  ShaderVaryings *v = nullptr;                          \
                                                        \
  void bindDefines(void *ptr) override {                \
    def = static_cast<ShaderDefines *>(ptr);            \
  }                                                     \
                                                        \
  void bindBuiltin(void *ptr) override {                \
    gl = static_cast<ShaderBuiltin *>(ptr);             \
  }                                                     \
                                                        \
  void bindShaderAttributes(void *ptr) override {       \
    a = static_cast<ShaderAttributes *>(ptr);           \
  }                                                     \
                                                        \
  void bindShaderUniforms(void *ptr) override {         \
    u = static_cast<ShaderUniforms *>(ptr);             \
  }                                                     \
                                                        \
  void bindShaderVaryings(void *ptr) override {         \
    v = static_cast<ShaderVaryings *>(ptr);             \
  }                                                     \
                                                        \
  size_t getShaderUniformsSize() override {             \
    return sizeof(ShaderUniforms);                      \
  }                                                     \
                                                        \
  size_t getShaderVaryingsSize() override {             \
    return sizeof(ShaderVaryings);                      \
  }

#define CREATE_SHADER_CLONE(T)                          \
  std::shared_ptr<ShaderSoft> clone() override {        \
    return std::make_shared<T>(*this);                  \
  }

}  // namespace SoftGL
