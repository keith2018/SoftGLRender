/*
 * SoftGLRender
 * @author 	: keith@robot9.me
 *
 */

#pragma once

#include <cstdint>
#include "Render/Software/ShaderProgramSoft.h"

namespace SoftGL {
namespace ShaderBlinnPhong {

struct ShaderDefines {
  uint8_t ALBEDO_MAP;
  uint8_t NORMAL_MAP;
  uint8_t EMISSIVE_MAP;
  uint8_t AO_MAP;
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

  // UniformsScene
  glm::vec3 u_ambientColor;
  glm::vec3 u_cameraPosition;
  glm::vec3 u_pointLightPosition;
  glm::vec3 u_pointLightColor;

  // UniformsMaterial
  glm::int32_t u_enableLight;
  glm::int32_t u_enableIBL;
  glm::int32_t u_enableShadow;
  glm::float32_t u_pointSize;
  glm::float32_t u_kSpecular;
  glm::vec4 u_baseColor;

  // Samplers
  Sampler2DSoft<RGBA> *u_albedoMap;
  Sampler2DSoft<RGBA> *u_normalMap;
  Sampler2DSoft<RGBA> *u_emissiveMap;
  Sampler2DSoft<RGBA> *u_aoMap;
  Sampler2DSoft<float> *u_shadowMap;
};

struct ShaderVaryings {
  glm::vec2 v_texCoord;
  glm::vec3 v_normalVector;
  glm::vec3 v_worldPos;
  glm::vec3 v_cameraDirection;
  glm::vec3 v_lightDirection;
  glm::vec4 v_shadowFragPos;

  glm::vec3 v_normal;
  glm::vec3 v_tangent;
};

class ShaderBlinnPhong : public ShaderSoft {
 public:
  CREATE_SHADER_OVERRIDE

  std::vector<std::string> &getDefines() override {
    static std::vector<std::string> defines = {
        "ALBEDO_MAP",
        "NORMAL_MAP",
        "EMISSIVE_MAP",
        "AO_MAP",
    };
    return defines;
  }

  std::vector<UniformDesc> &getUniformsDesc() override {
    static std::vector<UniformDesc> desc = {
        {"UniformsModel", offsetof(ShaderUniforms, u_reverseZ)},
        {"UniformsScene", offsetof(ShaderUniforms, u_ambientColor)},
        {"UniformsMaterial", offsetof(ShaderUniforms, u_enableLight)},
        {"u_albedoMap", offsetof(ShaderUniforms, u_albedoMap)},
        {"u_normalMap", offsetof(ShaderUniforms, u_normalMap)},
        {"u_emissiveMap", offsetof(ShaderUniforms, u_emissiveMap)},
        {"u_aoMap", offsetof(ShaderUniforms, u_aoMap)},
        {"u_shadowMap", offsetof(ShaderUniforms, u_shadowMap)},
    };
    return desc;
  };
};

class VS : public ShaderBlinnPhong {
 public:
  CREATE_SHADER_CLONE(VS)

  void shaderMain() override {
    glm::vec4 position = glm::vec4(a->a_position, 1.0);
    gl->Position = u->u_modelViewProjectionMatrix * position;
    v->v_texCoord = a->a_texCoord;
    v->v_shadowFragPos = u->u_shadowMVPMatrix * position;

    // world space
    v->v_worldPos = glm::vec3(u->u_modelMatrix * position);
    v->v_normalVector = glm::mat3(u->u_modelMatrix) * a->a_normal;
    v->v_lightDirection = u->u_pointLightPosition - v->v_worldPos;
    v->v_cameraDirection = u->u_cameraPosition - v->v_worldPos;

    if (def->NORMAL_MAP) {
      glm::vec3 N = glm::normalize(u->u_inverseTransposeModelMatrix * a->a_normal);
      glm::vec3 T = glm::normalize(u->u_inverseTransposeModelMatrix * a->a_tangent);
      v->v_normal = N;
      v->v_tangent = glm::normalize(T - glm::dot(T, N) * N);
    }
  }
};

class FS : public ShaderBlinnPhong {
 public:
  CREATE_SHADER_CLONE(FS)

  const float depthBiasCoeff = 0.00025f;
  const float depthBiasMin = 0.00005f;

  size_t getSamplerDerivativeOffset(BaseSampler<RGBA> *sampler) const override {
    return offsetof(ShaderVaryings, v_texCoord);
  }

  bool supportsQuadShading() const override { return true; }

  glm::vec3 computeNormal(const ShaderVaryings &var, const glm::vec4 &normalSample) const {
    if (def->NORMAL_MAP) {
      glm::vec3 N = glm::normalize(var.v_normal);
      glm::vec3 T = glm::normalize(var.v_tangent);
      T = glm::normalize(T - glm::dot(T, N) * N);
      glm::vec3 B = glm::cross(T, N);
      glm::vec3 tangentNormal = glm::vec3(normalSample) * 2.0f - 1.0f;
      return glm::normalize(glm::mat3(T, B, N) * tangentNormal);
    }
    return glm::normalize(var.v_normalVector);
  }

  float ShadowCalculation(const ShaderVaryings &var, glm::vec4 fragPos, glm::vec3 normal) const {
    glm::vec3 projCoords = glm::vec3(fragPos) / fragPos.w;
    float currentDepth = projCoords.z;
    if (currentDepth < 0.f || currentDepth > 1.f) {
      return 0.0f;
    }

    float bias = glm::max(depthBiasCoeff * (1.0f - glm::dot(normal, glm::normalize(var.v_lightDirection))), depthBiasMin);

    auto *shadowBuf = u->u_shadowMap->getTexture()->getImage().getBuffer(0)->buffer.get();
    int w = (int) shadowBuf->getWidth();
    int h = (int) shadowBuf->getHeight();
    int cx = (int) std::floor(projCoords.x * (float) w);
    int cy = (int) std::floor(projCoords.y * (float) h);
    if (shadowBuf->isLinear() && cx >= 1 && cx + 1 < w && cy >= 1 && cy + 1 < h) {
      float threshold = u->u_reverseZ ? (currentDepth + bias) : (currentDepth - bias);
      return simdShadowPCF3x3(shadowBuf->getRawDataPtr(), shadowBuf->getInnerWidth(), cx, cy, threshold, u->u_reverseZ != 0);
    }

    float shadow = 0.0f;
    glm::vec2 pixelOffset = 1.0f / glm::vec2((float) w, (float) h);
    for (int x = -1; x <= 1; ++x) {
      for (int y = -1; y <= 1; ++y) {
        float pcfDepth = texture(u->u_shadowMap, glm::vec2(projCoords) + glm::vec2(x, y) * pixelOffset);
        if (u->u_reverseZ) {
          shadow += currentDepth + bias < pcfDepth ? 1.0f : 0.0f;
        } else {
          shadow += currentDepth - bias > pcfDepth ? 1.0f : 0.0f;
        }
      }
    }
    return shadow * (1.0f / 9.0f);
  }

  glm::vec4 shadePixel(const ShaderVaryings &var,
                       const glm::vec4 &baseColor,
                       const glm::vec3 &N,
                       float ao,
                       const glm::vec3 &emissiveColor) const {
    const float pointLightRangeInverse = 1.0f / 5.f;
    glm::vec3 ambientColor = glm::vec3(baseColor) * u->u_ambientColor * ao;
    glm::vec3 diffuseColor(0.f);
    glm::vec3 specularColor(0.f);

    if (u->u_enableLight) {
      glm::vec3 lDir = var.v_lightDirection * pointLightRangeInverse;
      float attenuation = glm::clamp(1.0f - dot(lDir, lDir), 0.0f, 1.0f);

      glm::vec3 lightDirection = normalize(var.v_lightDirection);
      float diffuse = glm::max(dot(N, lightDirection), 0.0f);
      diffuseColor = u->u_pointLightColor * glm::vec3(baseColor) * diffuse * attenuation;

      glm::vec3 cameraDirection = normalize(var.v_cameraDirection);
      glm::vec3 halfVector = normalize(lightDirection + cameraDirection);
      float specularAngle = glm::max(dot(N, halfVector), 0.0f);
      float spec = specularAngle;
      spec *= spec;
      spec *= spec;
      spec *= spec;
      spec *= spec;
      spec *= spec;
      spec *= spec;
      spec *= spec;  // pow(specularAngle, 128)
      specularColor = u->u_kSpecular * glm::vec3(spec);

      if (u->u_enableShadow) {
        float shadow = 1.0f - ShadowCalculation(var, var.v_shadowFragPos, N);
        diffuseColor *= shadow;
        specularColor *= shadow;
      }
    }

    return glm::vec4(ambientColor + diffuseColor + specularColor + emissiveColor, baseColor.a);
  }

  void shaderMain() override {
    glm::vec4 baseColor = def->ALBEDO_MAP ? texture(u->u_albedoMap, v->v_texCoord) : u->u_baseColor;
    glm::vec4 normalSample = def->NORMAL_MAP ? texture(u->u_normalMap, v->v_texCoord) : glm::vec4(0.f);
    glm::vec3 N = computeNormal(*v, normalSample);
    float ao = def->AO_MAP ? texture(u->u_aoMap, v->v_texCoord).r : 1.f;
    glm::vec3 emissiveColor = def->EMISSIVE_MAP ? glm::vec3(texture(u->u_emissiveMap, v->v_texCoord)) : glm::vec3(0.f);
    gl->FragColor = shadePixel(*v, baseColor, N, ao, emissiveColor);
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
    const ShaderVaryings *vars[4] = {v0, v1, v2, v3};

    SimdF4 u4 = SimdF4::set(v0->v_texCoord.x, v1->v_texCoord.x, v2->v_texCoord.x, v3->v_texCoord.x);
    SimdF4 v4 = SimdF4::set(v0->v_texCoord.y, v1->v_texCoord.y, v2->v_texCoord.y, v3->v_texCoord.y);

    QuadSample2DPlan plan;
    auto sampleMapQuad = [&](Sampler2DSoft<RGBA> *sampler, glm::vec4 out[4]) {
      if (!sampler->planMatches(plan)) {
        float lod = sampler->useMipmaps()
                        ? BaseSampler<RGBA>::computeLod2D(v0->v_texCoord, v1->v_texCoord, v2->v_texCoord,
                                                          sampler->width(), sampler->height())
                        : 0.f;
        sampler->prepareQuadPlan(plan, u4, v4, lod);
      }
      sampler->sampleQuadWithPlan(plan, activeMask, out);
    };

    glm::vec4 baseColor[4], normalSample[4], aoSample[4], emissiveSample[4];
    if (def->ALBEDO_MAP) {
      sampleMapQuad(u->u_albedoMap, baseColor);
    } else {
      for (int i = 0; i < 4; i++) baseColor[i] = u->u_baseColor;
    }
    if (def->NORMAL_MAP) sampleMapQuad(u->u_normalMap, normalSample);
    if (def->AO_MAP) sampleMapQuad(u->u_aoMap, aoSample);
    if (def->EMISSIVE_MAP) sampleMapQuad(u->u_emissiveMap, emissiveSample);

    for (int i = 0; i < 4; i++) {
      if (!(activeMask & (1u << i))) continue;
      glm::vec3 N = computeNormal(*vars[i], def->NORMAL_MAP ? normalSample[i] : glm::vec4(0.f));
      float ao = def->AO_MAP ? aoSample[i].r : 1.f;
      glm::vec3 emissive = def->EMISSIVE_MAP ? glm::vec3(emissiveSample[i]) : glm::vec3(0.f);
      outColors[i] = shadePixel(*vars[i], baseColor[i], N, ao, emissive);
    }
  }
};

}
}
