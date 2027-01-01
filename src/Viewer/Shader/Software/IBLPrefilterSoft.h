/*
 * SoftGLRender
 * @author 	: keith@robot9.me
 *
 */

#pragma once

#include <cstdint>
#include "Render/Software/ShaderProgramSoft.h"

namespace SoftGL {
namespace ShaderIBLPrefilter {

struct ShaderDefines {
};

struct ShaderAttributes {
  glm::vec3 a_position;
  glm::vec2 a_texCoord;
  glm::vec3 a_normal;
  glm::vec3 a_tangent;
};

struct ShaderUniforms {
  // UniformsModel
  glm::int32_t u_reverseZ;
  glm::mat4 u_modelMatrix;
  glm::mat4 u_modelViewProjectionMatrix;
  glm::mat3 u_inverseTransposeModelMatrix;
  glm::mat4 u_shadowMVPMatrix;

  // UniformsPrefilter
  float u_srcResolution;
  float u_roughness;

  // Samplers
  SamplerCubeSoft<RGBA> *u_cubeMap;
};

struct ShaderVaryings {
  glm::vec3 v_worldPos;
};

class ShaderIBLPrefilter : public ShaderSoft {
 public:
  CREATE_SHADER_OVERRIDE

  std::vector<std::string> &getDefines() override {
    static std::vector<std::string> defines;
    return defines;
  }

  std::vector<UniformDesc> &getUniformsDesc() override {
    static std::vector<UniformDesc> desc = {
        {"UniformsModel", offsetof(ShaderUniforms, u_reverseZ)},
        {"UniformsPrefilter", offsetof(ShaderUniforms, u_srcResolution)},
        {"u_cubeMap", offsetof(ShaderUniforms, u_cubeMap)},
    };
    return desc;
  };
};

class VS : public ShaderIBLPrefilter {
 public:
  CREATE_SHADER_CLONE(VS)

  void shaderMain() override {
    glm::vec4 pos = u->u_modelViewProjectionMatrix * glm::vec4(a->a_position, 1.0);
    gl->Position = pos;
    gl->Position.z = pos.w;
    v->v_worldPos = a->a_position;
  }
};

class FS : public ShaderIBLPrefilter {
 public:
  CREATE_SHADER_CLONE(FS)

  // http://holger.dammertz.org/stuff/notes_HammersleyOnHemisphere.html
  static float RadicalInverse_VdC(uint32_t bits) {
    bits = (bits << 16u) | (bits >> 16u);
    bits = ((bits & 0x55555555u) << 1u) | ((bits & 0xAAAAAAAAu) >> 1u);
    bits = ((bits & 0x33333333u) << 2u) | ((bits & 0xCCCCCCCCu) >> 2u);
    bits = ((bits & 0x0F0F0F0Fu) << 4u) | ((bits & 0xF0F0F0F0u) >> 4u);
    bits = ((bits & 0x00FF00FFu) << 8u) | ((bits & 0xFF00FF00u) >> 8u);
    return float((bits) * 2.3283064365386963e-10);
  }

  static glm::vec2 Hammersley(uint32_t i, uint32_t N) {
    return {float(i) / float(N), RadicalInverse_VdC(i)};
  }

  void shaderMain() override {
    glm::vec3 N = normalize(v->v_worldPos);
    glm::vec3 R = N;
    glm::vec3 V = R;

    const uint32_t SAMPLE_COUNT = 1024u;
    const float roughness = u->u_roughness;
    const float a = roughness * roughness;
    const float a2 = a * a;
    const float resolution = u->u_srcResolution;
    const float saTexel = 4.0f * PI / (6.0f * resolution * resolution);

    // Precompute tangent basis once per fragment instead of per sample.
    glm::vec3 up = std::fabs(N.z) < 0.999f ? glm::vec3(0.0f, 0.0f, 1.0f) : glm::vec3(1.0f, 0.0f, 0.0f);
    glm::vec3 tangent = glm::normalize(glm::cross(up, N));
    glm::vec3 bitangent = glm::cross(N, tangent);

    glm::vec3 prefilteredColor(0.0f);
    float totalWeight = 0.0f;

    glm::vec3 batchDirs[4];
    float batchLods[4];
    float batchWeights[4];
    int batchCnt = 0;

    auto flushBatch = [&]() {
      if (batchCnt == 0) return;
      for (int k = batchCnt; k < 4; k++) {
        batchDirs[k] = batchDirs[0];
        batchLods[k] = batchLods[0];
      }
      glm::vec4 samples[4];
      uint8_t mask = (uint8_t) ((1u << batchCnt) - 1u);
      u->u_cubeMap->textureCubeLod4Float4(batchDirs, batchLods, mask, samples);
      for (int k = 0; k < batchCnt; k++) {
        prefilteredColor += glm::vec3(samples[k]) * batchWeights[k];
        totalWeight += batchWeights[k];
      }
      batchCnt = 0;
    };

    for (uint32_t i = 0u; i < SAMPLE_COUNT; ++i) {
      glm::vec2 Xi = Hammersley(i, SAMPLE_COUNT);
      float phi = 2.0f * PI * Xi.x;
      float cosTheta = std::sqrt((1.0f - Xi.y) / (1.0f + (a2 - 1.0f) * Xi.y));
      float sinTheta = std::sqrt(std::max(0.0f, 1.0f - cosTheta * cosTheta));
      glm::vec3 H = glm::normalize(tangent * (std::cos(phi) * sinTheta) +
                                   bitangent * (std::sin(phi) * sinTheta) +
                                   N * cosTheta);
      float VdotH = glm::dot(V, H);
      glm::vec3 L = glm::normalize(2.0f * VdotH * H - V);

      float NdotL = glm::max(glm::dot(N, L), 0.0f);
      if (NdotL > 0.0f) {
        float NdotH = glm::max(glm::dot(N, H), 0.0f);
        float HdotV = glm::max(VdotH, 0.0f);
        float denom = (NdotH * NdotH * (a2 - 1.0f) + 1.0f);
        float D = a2 / (PI * denom * denom);
        float pdf = D * NdotH / (4.0f * HdotV) + 0.0001f;
        float saSample = 1.0f / (float(SAMPLE_COUNT) * pdf + 0.0001f);
        float mipLevel = roughness == 0.0f ? 0.0f : 0.5f * std::log2(saSample / saTexel);

        batchDirs[batchCnt] = L;
        batchLods[batchCnt] = mipLevel;
        batchWeights[batchCnt] = NdotL;
        if (++batchCnt == 4) {
          flushBatch();
        }
      }
    }
    flushBatch();

    prefilteredColor = prefilteredColor / totalWeight;
    gl->FragColor = glm::vec4(prefilteredColor, 1.0f);
  }
};

}
}
