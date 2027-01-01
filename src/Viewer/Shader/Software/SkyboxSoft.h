/*
 * SoftGLRender
 * @author 	: keith@robot9.me
 *
 */

#pragma once

#include <cstdint>
#include "Render/Software/ShaderProgramSoft.h"

namespace SoftGL {
namespace ShaderSkybox {

struct ShaderDefines {
  uint8_t EQUIRECTANGULAR_MAP;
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
  Sampler2DSoft<RGBA> *u_equirectangularMap;
  SamplerCubeSoft<RGBA> *u_cubeMap;
};

struct ShaderVaryings {
  glm::vec3 v_worldPos;
};

class ShaderSkybox : public ShaderSoft {
 public:
  CREATE_SHADER_OVERRIDE

  std::vector<std::string> &getDefines() override {
    static std::vector<std::string> defines = {
        "EQUIRECTANGULAR_MAP",
    };
    return defines;
  }

  std::vector<UniformDesc> &getUniformsDesc() override {
    static std::vector<UniformDesc> desc = {
        {"UniformsModel", offsetof(ShaderUniforms, u_reverseZ)},
        {"u_equirectangularMap", offsetof(ShaderUniforms, u_equirectangularMap)},
        {"u_cubeMap", offsetof(ShaderUniforms, u_cubeMap)},
    };
    return desc;
  };
};

class VS : public ShaderSkybox {
 public:
  CREATE_SHADER_CLONE(VS)

  void shaderMain() override {
    glm::vec4 pos = u->u_modelViewProjectionMatrix * glm::vec4(a->a_position, 1.0f);
    gl->Position = glm::vec4(pos.x, pos.y, pos.w, pos.w);

    if (u->u_reverseZ) {
      gl->Position.z = 0.f;
    }

    v->v_worldPos = a->a_position;
  }
};

class FS : public ShaderSkybox {
 public:
  CREATE_SHADER_CLONE(FS)

  static glm::vec2 SampleSphericalMap(glm::vec3 dir) {
    glm::vec2 uv = glm::vec2(glm::atan(dir.z, dir.x), asin(-dir.y));
    uv *= glm::vec2(0.1591f, 0.3183f);
    uv += 0.5f;
    return uv;
  }

  bool supportsQuadShading() const override { return true; }

  void shaderMain() override {
    if (def->EQUIRECTANGULAR_MAP) {
      glm::vec2 uv = SampleSphericalMap(normalize(v->v_worldPos));
      gl->FragColor = texture(u->u_equirectangularMap, uv);
    } else {
      gl->FragColor = texture(u->u_cubeMap, v->v_worldPos);
    }
  }

  void shaderMainQuad(void *const varyings[4],
                      const glm::vec4 fragCoords[4],
                      bool frontFacing,
                      uint8_t activeMask,
                      glm::vec4 outColors[4],
                      bool outDiscard[4]) override {
    const auto *v0 = static_cast<const ShaderVaryings *>(varyings[0]);
    const auto *v1 = static_cast<const ShaderVaryings *>(varyings[1]);
    const auto *v2 = static_cast<const ShaderVaryings *>(varyings[2]);
    const auto *v3 = static_cast<const ShaderVaryings *>(varyings[3]);

    if (def->EQUIRECTANGULAR_MAP) {
      glm::vec2 uv0 = SampleSphericalMap(glm::normalize(v0->v_worldPos));
      glm::vec2 uv1 = SampleSphericalMap(glm::normalize(v1->v_worldPos));
      glm::vec2 uv2 = SampleSphericalMap(glm::normalize(v2->v_worldPos));
      glm::vec2 uv3 = SampleSphericalMap(glm::normalize(v3->v_worldPos));
      SimdF4 u4 = SimdF4::set(uv0.x, uv1.x, uv2.x, uv3.x);
      SimdF4 v4 = SimdF4::set(uv0.y, uv1.y, uv2.y, uv3.y);
      u->u_equirectangularMap->texture2DQuadFloat4(u4, v4, 0.f, activeMask, outColors);
    } else {
      glm::vec3 dirs[4] = {v0->v_worldPos, v1->v_worldPos, v2->v_worldPos, v3->v_worldPos};
      u->u_cubeMap->textureCube4Float4(dirs, activeMask, outColors);
    }
  }
};

}
}
