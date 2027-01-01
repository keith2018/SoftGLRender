/*
 * SoftGLRender
 * @author 	: keith@robot9.me
 *
 */

#pragma once

#include <cstdint>
#include "Render/Software/ShaderProgramSoft.h"

namespace SoftGL {
namespace ShaderIBLIrradiance {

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

  // Samplers
  SamplerCubeSoft<RGBA> *u_cubeMap;
};

struct ShaderVaryings {
  glm::vec3 v_worldPos;
};

class ShaderIBLIrradiance : public ShaderSoft {
 public:
  CREATE_SHADER_OVERRIDE

  std::vector<std::string> &getDefines() override {
    static std::vector<std::string> defines;
    return defines;
  }

  std::vector<UniformDesc> &getUniformsDesc() override {
    static std::vector<UniformDesc> desc = {
        {"UniformsModel", offsetof(ShaderUniforms, u_reverseZ)},
        {"u_cubeMap", offsetof(ShaderUniforms, u_cubeMap)},
    };
    return desc;
  };
};

class VS : public ShaderIBLIrradiance {
 public:
  CREATE_SHADER_CLONE(VS)

  void shaderMain() override {
    glm::vec4 pos = u->u_modelViewProjectionMatrix * glm::vec4(a->a_position, 1.0);
    gl->Position = pos;
    gl->Position.z = pos.w;
    v->v_worldPos = a->a_position;
  }
};

class FS : public ShaderIBLIrradiance {
 public:
  CREATE_SHADER_CLONE(FS)

  void shaderMain() override {
    static const struct TrigTable {
      std::vector<float> cosPhi, sinPhi;
      std::vector<float> cosTheta, sinTheta, weightTheta;
      TrigTable() {
        const float delta = 0.025f;
        for (float phi = 0.0f; phi < 2.0f * PI; phi += delta) {
          cosPhi.push_back(std::cos(phi));
          sinPhi.push_back(std::sin(phi));
        }
        for (float theta = 0.0f; theta < 0.5f * PI; theta += delta) {
          float c = std::cos(theta);
          float s = std::sin(theta);
          cosTheta.push_back(c);
          sinTheta.push_back(s);
          weightTheta.push_back(c * s);
        }
      }
    } tbl;

    glm::vec3 N = normalize(v->v_worldPos);
    glm::vec3 up(0.0f, 1.0f, 0.0f);
    glm::vec3 right = glm::normalize(glm::cross(up, N));
    up = glm::normalize(glm::cross(N, right));

    glm::vec3 irradiance(0.0f);
    const size_t nPhi = tbl.cosPhi.size();
    const size_t nTheta = tbl.cosTheta.size();

    glm::vec3 batchDirs[4];
    float batchWeights[4];
    int batchCnt = 0;

    auto flushBatch = [&]() {
      if (batchCnt == 0) return;
      for (int k = batchCnt; k < 4; k++) batchDirs[k] = batchDirs[0];
      glm::vec4 samples[4];
      uint8_t mask = (uint8_t) ((1u << batchCnt) - 1u);
      u->u_cubeMap->textureCube4Float4(batchDirs, mask, samples);
      for (int k = 0; k < batchCnt; k++) {
        irradiance += glm::vec3(samples[k]) * batchWeights[k];
      }
      batchCnt = 0;
    };

    for (size_t pi = 0; pi < nPhi; pi++) {
      glm::vec3 phiDir = tbl.cosPhi[pi] * right + tbl.sinPhi[pi] * up;
      for (size_t ti = 0; ti < nTheta; ti++) {
        batchDirs[batchCnt] = tbl.sinTheta[ti] * phiDir + tbl.cosTheta[ti] * N;
        batchWeights[batchCnt] = tbl.weightTheta[ti];
        if (++batchCnt == 4) {
          flushBatch();
        }
      }
    }
    flushBatch();

    irradiance = PI * irradiance * (1.0f / (float) (nPhi * nTheta));
    gl->FragColor = glm::vec4(irradiance, 1.0f);
  }
};

}
}
