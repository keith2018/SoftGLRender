/*
 * SoftGLRender
 * @author 	: keith@robot9.me
 *
 */

#pragma once

#include <cstdint>
#include "Render/Software/ShaderProgramSoft.h"

namespace SoftGL {
namespace ShaderPbrIBL {

struct ShaderDefines {
  uint8_t ALBEDO_MAP;
  uint8_t NORMAL_MAP;
  uint8_t EMISSIVE_MAP;
  uint8_t AO_MAP;
  uint8_t METALROUGHNESS_MAP;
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

  Sampler2DSoft<RGBA> *u_metalRoughnessMap;

  SamplerCubeSoft<RGBA> *u_irradianceMap;
  SamplerCubeSoft<RGBA> *u_prefilterMap;
};

struct ShaderVaryings {
  glm::vec2 v_texCoord;
  glm::vec3 v_normalVector;
  glm::vec3 v_worldPos;
  glm::vec3 v_cameraDirection;
  glm::vec3 v_lightDirection;

  glm::vec3 v_normal;
  glm::vec3 v_tangent;
};

class ShaderPbrIBL : public ShaderSoft {
 public:
  CREATE_SHADER_OVERRIDE

  std::vector<std::string> &getDefines() override {
    static std::vector<std::string> defines = {
        "ALBEDO_MAP",
        "NORMAL_MAP",
        "EMISSIVE_MAP",
        "AO_MAP",
        "METALROUGHNESS_MAP",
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
        {"u_metalRoughnessMap", offsetof(ShaderUniforms, u_metalRoughnessMap)},
        {"u_irradianceMap", offsetof(ShaderUniforms, u_irradianceMap)},
        {"u_prefilterMap", offsetof(ShaderUniforms, u_prefilterMap)},
    };
    return desc;
  };
};

class VS : public ShaderPbrIBL {
 public:
  CREATE_SHADER_CLONE(VS)

  void shaderMain() override {
    glm::vec4 position = glm::vec4(a->a_position, 1.0);
    gl->Position = u->u_modelViewProjectionMatrix * position;
    v->v_texCoord = a->a_texCoord;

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

class FS : public ShaderPbrIBL {
 public:
  CREATE_SHADER_CLONE(FS)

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

  static float DistributionGGX(glm::vec3 N, glm::vec3 H, float roughness) {
    float a = roughness * roughness;
    float a2 = a * a;
    float NdotH = glm::max(glm::dot(N, H), 0.0f);
    float NdotH2 = NdotH * NdotH;

    float nom = a2;
    float denom = (NdotH2 * (a2 - 1.0f) + 1.0f);
    denom = PI * denom * denom;

    return nom / denom;
  }

  static float GeometrySchlickGGX(float NdotV, float roughness) {
    float r = (roughness + 1.0f);
    float k = (r * r) / 8.0f;

    float nom = NdotV;
    float denom = NdotV * (1.0f - k) + k;

    return nom / denom;
  }

  static float GeometrySmith(glm::vec3 N, glm::vec3 V, glm::vec3 L, float roughness) {
    float NdotV = glm::max(glm::dot(N, V), 0.0f);
    float NdotL = glm::max(glm::dot(N, L), 0.0f);
    float ggx2 = GeometrySchlickGGX(NdotV, roughness);
    float ggx1 = GeometrySchlickGGX(NdotL, roughness);

    return ggx1 * ggx2;
  }

  static glm::vec3 FresnelSchlick(float cosTheta, glm::vec3 F0) {
    float x = glm::clamp(1.0f - cosTheta, 0.0f, 1.0f);
    float x2 = x * x;
    return F0 + (1.0f - F0) * (x2 * x2 * x);
  }

  static glm::vec3 FresnelSchlickRoughness(float cosTheta, glm::vec3 F0, float roughness) {
    float x = glm::clamp(1.0f - cosTheta, 0.0f, 1.0f);
    float x2 = x * x;
    return F0 + (glm::max(glm::vec3(1.0f - roughness), F0) - F0) * (x2 * x2 * x);
  }

  static inline float fastPow22(float c) {
    static const struct Lut {
      float data[1025];
      Lut() {
        for (int i = 0; i <= 1024; i++) {
          data[i] = std::pow((float) i / 1024.f, 2.2f);
        }
      }
    } lut;
    if (c <= 0.f) return 0.f;
    if (c >= 1.f) return 1.f;
    return lut.data[(int) (c * 1024.f + 0.5f)];
  }

  static inline float fastInvPow22(float c) {
    static const struct Lut {
      float data[1025];
      Lut() {
        for (int i = 0; i <= 1024; i++) {
          data[i] = std::pow((float) i / 1024.f, 2.0f / 2.2f);
        }
      }
    } lut;
    if (c <= 0.f) return 0.f;
    if (c >= 1.f) return 1.f;
    return lut.data[(int) (std::sqrt(c) * 1024.f + 0.5f)];
  }

  static glm::vec3 EnvBRDFApprox(glm::vec3 SpecularColor, float Roughness, float NdotV) {
    // [ Lazarov 2013, "Getting More Physical in Call of Duty: Black Ops II" ]
    // Adaptation to fit our G term.
    const glm::vec4 c0 = glm::vec4(-1, -0.0275, -0.572, 0.022);
    const glm::vec4 c1 = glm::vec4(1, 0.0425, 1.04, -0.04);
    glm::vec4 r = Roughness * c0 + c1;
    float a004 = glm::min(r.x * r.x, glm::exp2(-9.28f * NdotV)) * r.x + r.y;
    glm::vec2 AB = glm::vec2(-1.04f, 1.04f) * a004 + glm::vec2(r.z, r.w);

    // Anything less than 2% is physically impossible and is instead considered to be shadowing
    // Note: this is needed for the 'specular' show flag to work, since it uses a SpecularColor of 0
    AB.y *= glm::max(0.f, glm::min(1.f, 50.0f * SpecularColor.g));

    return SpecularColor * AB.x + AB.y;
  }

  glm::vec4 shadePixel(const ShaderVaryings &var,
                       const glm::vec4 &albedoRgba,
                       const glm::vec3 &N,
                       float metallic,
                       float roughness,
                       float ao,
                       const glm::vec3 &emissive,
                       const glm::vec3 *irradianceIn = nullptr,
                       const glm::vec3 *prefilteredIn = nullptr) const {
    const float pointLightRangeInverse = 1.0f / 5.f;
    glm::vec3 albedo(fastPow22(albedoRgba.r), fastPow22(albedoRgba.g), fastPow22(albedoRgba.b));
    glm::vec3 V = glm::normalize(var.v_cameraDirection);
    glm::vec3 F0 = glm::mix(glm::vec3(0.04f), albedo, metallic);

    glm::vec3 Lo(0.0f);
    if (u->u_enableLight) {
      glm::vec3 L = glm::normalize(var.v_lightDirection);
      glm::vec3 H = glm::normalize(V + L);

      glm::vec3 lDir = var.v_lightDirection * pointLightRangeInverse;
      float attenuation = glm::clamp(1.0f - glm::dot(lDir, lDir), 0.0f, 1.0f);
      glm::vec3 radiance = u->u_pointLightColor * attenuation;

      float NDF = DistributionGGX(N, H, roughness);
      float G = GeometrySmith(N, V, L, roughness);
      glm::vec3 F = FresnelSchlick(glm::max(glm::dot(H, V), 0.0f), F0);

      glm::vec3 numerator = NDF * G * F;
      float denominator = 4.0f * glm::max(glm::dot(N, V), 0.0f) * glm::max(glm::dot(N, L), 0.0f) + 0.0001f;
      glm::vec3 specular = numerator / denominator;

      glm::vec3 kD = (glm::vec3(1.0f) - F) * (1.0f - metallic);
      float NdotL = glm::max(glm::dot(N, L), 0.0f);
      Lo += (kD * albedo / PI + specular) * radiance * NdotL;
    }

    glm::vec3 ambient(0.f);
    if (u->u_enableIBL) {
      float NdotV = glm::max(glm::dot(N, V), 0.0f);
      glm::vec3 F = FresnelSchlickRoughness(NdotV, F0, roughness);
      glm::vec3 kD = (1.0f - F) * (1.0f - metallic);

      glm::vec3 irradiance = irradianceIn ? *irradianceIn : glm::vec3(texture(u->u_irradianceMap, N));
      glm::vec3 prefilteredColor;
      if (prefilteredIn) {
        prefilteredColor = *prefilteredIn;
      } else {
        glm::vec3 R = glm::reflect(-V, N);
        prefilteredColor = glm::vec3(textureLod(u->u_prefilterMap, R, roughness * 4.0f));
      }
      glm::vec3 specular = prefilteredColor * EnvBRDFApprox(F, roughness, NdotV);
      ambient = (kD * irradiance * albedo + specular) * ao;
    } else {
      ambient = u->u_ambientColor * albedo * ao;
    }

    glm::vec3 color = ambient + Lo;
    color = glm::vec3(fastInvPow22(color.r), fastInvPow22(color.g), fastInvPow22(color.b));
    return glm::vec4(color + emissive, albedoRgba.a);
  }

  void shaderMain() override {
    glm::vec4 albedoRgba = def->ALBEDO_MAP ? texture(u->u_albedoMap, v->v_texCoord) : u->u_baseColor;
    float metallic = 0.0f, roughness = 1.0f;
    if (def->METALROUGHNESS_MAP) {
      glm::vec4 mr = texture(u->u_metalRoughnessMap, v->v_texCoord);
      metallic = mr.b;
      roughness = mr.g;
    }
    float ao = def->AO_MAP ? texture(u->u_aoMap, v->v_texCoord).r : 1.f;
    glm::vec4 normalSample = def->NORMAL_MAP ? texture(u->u_normalMap, v->v_texCoord) : glm::vec4(0.f);
    glm::vec3 N = computeNormal(*v, normalSample);
    glm::vec3 emissive = def->EMISSIVE_MAP ? glm::vec3(texture(u->u_emissiveMap, v->v_texCoord)) : glm::vec3(0.f);
    gl->FragColor = shadePixel(*v, albedoRgba, N, metallic, roughness, ao, emissive);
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

    // Share one 4-wide addressing plan across all maps matching size/wrap/filter.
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

    glm::vec4 albedo[4], normalSample[4], mrSample[4], aoSample[4], emissiveSample[4];
    if (def->ALBEDO_MAP) {
      sampleMapQuad(u->u_albedoMap, albedo);
    } else {
      for (int i = 0; i < 4; i++) albedo[i] = u->u_baseColor;
    }
    if (def->METALROUGHNESS_MAP) sampleMapQuad(u->u_metalRoughnessMap, mrSample);
    if (def->AO_MAP) sampleMapQuad(u->u_aoMap, aoSample);
    if (def->NORMAL_MAP) sampleMapQuad(u->u_normalMap, normalSample);
    if (def->EMISSIVE_MAP) sampleMapQuad(u->u_emissiveMap, emissiveSample);

    glm::vec3 normals[4], reflDirs[4];
    float metallics[4], roughnesses[4], prefilterLods[4];
    for (int i = 0; i < 4; i++) {
      if (!(activeMask & (1u << i))) {
        normals[i] = glm::vec3(0.f, 0.f, 1.f);
        reflDirs[i] = glm::vec3(0.f, 0.f, 1.f);
        prefilterLods[i] = 0.f;
        continue;
      }
      metallics[i] = def->METALROUGHNESS_MAP ? mrSample[i].b : 0.0f;
      roughnesses[i] = def->METALROUGHNESS_MAP ? mrSample[i].g : 1.0f;
      normals[i] = computeNormal(*vars[i], def->NORMAL_MAP ? normalSample[i] : glm::vec4(0.f));
      if (u->u_enableIBL) {
        glm::vec3 V = glm::normalize(vars[i]->v_cameraDirection);
        reflDirs[i] = glm::reflect(-V, normals[i]);
        prefilterLods[i] = roughnesses[i] * 4.0f;
      }
    }

    glm::vec4 irrSample[4], prefSample[4];
    if (u->u_enableIBL) {
      u->u_irradianceMap->textureCube4Float4(normals, activeMask, irrSample);
      u->u_prefilterMap->textureCubeLod4Float4(reflDirs, prefilterLods, activeMask, prefSample);
    }

    for (int i = 0; i < 4; i++) {
      if (!(activeMask & (1u << i))) continue;
      float ao = def->AO_MAP ? aoSample[i].r : 1.f;
      glm::vec3 emissive = def->EMISSIVE_MAP ? glm::vec3(emissiveSample[i]) : glm::vec3(0.f);
      glm::vec3 irr = u->u_enableIBL ? glm::vec3(irrSample[i]) : glm::vec3(0.f);
      glm::vec3 pref = u->u_enableIBL ? glm::vec3(prefSample[i]) : glm::vec3(0.f);
      outColors[i] = shadePixel(*vars[i], albedo[i], normals[i], metallics[i], roughnesses[i], ao, emissive,
                                u->u_enableIBL ? &irr : nullptr,
                                u->u_enableIBL ? &pref : nullptr);
    }
  }
};

}
}
