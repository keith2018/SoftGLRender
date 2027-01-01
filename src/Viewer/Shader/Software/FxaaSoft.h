/*
 * SoftGLRender
 * @author 	: keith@robot9.me
 *
 */

#pragma once

#include <cstdint>
#include "Render/Software/ShaderProgramSoft.h"

namespace SoftGL {
namespace ShaderFXAA {

struct ShaderDefines {
};

struct ShaderAttributes {
  glm::vec3 a_position;
  glm::vec2 a_texCoord;
  glm::vec3 a_normal;
  glm::vec3 a_tangent;
};

struct ShaderUniforms {
  // UniformsQuadFilter
  glm::vec2 u_screenSize;

  // Samplers
  Sampler2DSoft<RGBA> *u_screenTexture;
};

struct ShaderVaryings {
  glm::vec2 v_texCoord;
};

class ShaderFXAA : public ShaderSoft {
 public:
  CREATE_SHADER_OVERRIDE

  std::vector<std::string> &getDefines() override {
    static std::vector<std::string> defines;
    return defines;
  }

  std::vector<UniformDesc> &getUniformsDesc() override {
    static std::vector<UniformDesc> desc = {
        {"UniformsQuadFilter", offsetof(ShaderUniforms, u_screenSize)},
        {"u_screenTexture", offsetof(ShaderUniforms, u_screenTexture)},
    };
    return desc;
  };
};

class VS : public ShaderFXAA {
 public:
  CREATE_SHADER_CLONE(VS)

  void shaderMain() override {
    gl->Position = glm::vec4(a->a_position, 1.0);
    v->v_texCoord = a->a_texCoord;
  }
};

class FS : public ShaderFXAA {
 public:
  CREATE_SHADER_CLONE(FS)

  // Ref: https://github.com/kosua20/Rendu/blob/master/resources/common/shaders/screens/fxaa.frag

  // Settings for FXAA.
#define EDGE_THRESHOLD_MIN 0.0312f
#define EDGE_THRESHOLD_MAX 0.125f
#define QUALITY(q) ((q) < 5.f ? 1.0f : ((q) > 5.f ? ((q) < 10.f ? 2.0f : ((q) < 11.f ? 4.0f : 8.0f)) : 1.5f))
#define ITERATIONS 12
#define SUBPIXEL_QUALITY 0.75f

  static inline float rgb2luma(glm::vec3 rgb) {
    return glm::dot(rgb, glm::vec3(0.299f, 0.587f, 0.114f));
  }

  static inline float rgba8Luma(RGBA c) {
    return (0.299f * (float) c.r + 0.587f * (float) c.g + 0.114f * (float) c.b) * kInv255;
  }

  bool supportsQuadShading() const override { return true; }

  glm::vec3 fxaaAt(const glm::vec2 &texCoord) const {
    glm::vec2 inverseScreenSize = glm::vec2(1.0f) / u->u_screenSize;
    const Buffer<RGBA> *buf = u->u_screenTexture->getImage()->levels[0]->buffer.get();
    const int w = (int) buf->getWidth();
    const int h = (int) buf->getHeight();
    const float fx = texCoord.x * (float) w - 0.5f;
    const float fy = texCoord.y * (float) h - 0.5f;
    const int ix = (int) std::round(fx);
    const int iy = (int) std::round(fy);
    const bool directTexel = buf->isLinear() &&
                             ix >= 1 && ix + 1 < w && iy >= 1 && iy + 1 < h &&
                             std::fabs(fx - (float) ix) < 1e-4f && std::fabs(fy - (float) iy) < 1e-4f;

    glm::vec3 colorCenter;
    float lumaCenter, lumaDown, lumaUp, lumaLeft, lumaRight;
    if (directTexel) {
      const RGBA *data = buf->getRawDataPtr();
      size_t stride = buf->getInnerWidth();
      const RGBA *rowC = data + (size_t) iy * stride + ix;
      colorCenter = glm::vec3(simdRgba8ToVec4(rowC[0]));
      lumaCenter = rgb2luma(colorCenter);
      lumaDown = rgba8Luma(rowC[-(ptrdiff_t) stride]);
      lumaUp = rgba8Luma(rowC[stride]);
      lumaLeft = rgba8Luma(rowC[-1]);
      lumaRight = rgba8Luma(rowC[1]);
    } else {
      colorCenter = glm::vec3(texture(u->u_screenTexture, texCoord));
      lumaCenter = rgb2luma(colorCenter);
      lumaDown = rgb2luma(glm::vec3(textureLodOffset(u->u_screenTexture, texCoord, 0.f, glm::ivec2(0, -1))));
      lumaUp = rgb2luma(glm::vec3(textureLodOffset(u->u_screenTexture, texCoord, 0.f, glm::ivec2(0, 1))));
      lumaLeft = rgb2luma(glm::vec3(textureLodOffset(u->u_screenTexture, texCoord, 0.f, glm::ivec2(-1, 0))));
      lumaRight = rgb2luma(glm::vec3(textureLodOffset(u->u_screenTexture, texCoord, 0.f, glm::ivec2(1, 0))));
    }

    float lumaMin = glm::min(lumaCenter, glm::min(glm::min(lumaDown, lumaUp), glm::min(lumaLeft, lumaRight)));
    float lumaMax = glm::max(lumaCenter, glm::max(glm::max(lumaDown, lumaUp), glm::max(lumaLeft, lumaRight)));
    float lumaRange = lumaMax - lumaMin;

    if (lumaRange < glm::max(EDGE_THRESHOLD_MIN, lumaMax * EDGE_THRESHOLD_MAX)) {
      return colorCenter;
    }

    float lumaDownLeft, lumaUpRight, lumaUpLeft, lumaDownRight;
    if (directTexel) {
      const RGBA *data = buf->getRawDataPtr();
      size_t stride = buf->getInnerWidth();
      const RGBA *rowD = data + (size_t) (iy - 1) * stride + ix;
      const RGBA *rowU = data + (size_t) (iy + 1) * stride + ix;
      lumaDownLeft = rgba8Luma(rowD[-1]);
      lumaDownRight = rgba8Luma(rowD[1]);
      lumaUpLeft = rgba8Luma(rowU[-1]);
      lumaUpRight = rgba8Luma(rowU[1]);
    } else {
      lumaDownLeft = rgb2luma(glm::vec3(textureLodOffset(u->u_screenTexture, texCoord, 0.f, glm::ivec2(-1, -1))));
      lumaUpRight = rgb2luma(glm::vec3(textureLodOffset(u->u_screenTexture, texCoord, 0.f, glm::ivec2(1, 1))));
      lumaUpLeft = rgb2luma(glm::vec3(textureLodOffset(u->u_screenTexture, texCoord, 0.f, glm::ivec2(-1, 1))));
      lumaDownRight = rgb2luma(glm::vec3(textureLodOffset(u->u_screenTexture, texCoord, 0.f, glm::ivec2(1, -1))));
    }

    float lumaDownUp = lumaDown + lumaUp;
    float lumaLeftRight = lumaLeft + lumaRight;
    float lumaLeftCorners = lumaDownLeft + lumaUpLeft;
    float lumaDownCorners = lumaDownLeft + lumaDownRight;
    float lumaRightCorners = lumaDownRight + lumaUpRight;
    float lumaUpCorners = lumaUpRight + lumaUpLeft;

    float edgeHorizontal = std::fabs(-2.0f * lumaLeft + lumaLeftCorners) + std::fabs(-2.0f * lumaCenter + lumaDownUp) * 2.0f
        + std::fabs(-2.0f * lumaRight + lumaRightCorners);
    float edgeVertical = std::fabs(-2.0f * lumaUp + lumaUpCorners) + std::fabs(-2.0f * lumaCenter + lumaLeftRight) * 2.0f
        + std::fabs(-2.0f * lumaDown + lumaDownCorners);

    bool isHorizontal = (edgeHorizontal >= edgeVertical);
    float stepLength = isHorizontal ? inverseScreenSize.y : inverseScreenSize.x;

    float luma1 = isHorizontal ? lumaDown : lumaLeft;
    float luma2 = isHorizontal ? lumaUp : lumaRight;
    float gradient1 = luma1 - lumaCenter;
    float gradient2 = luma2 - lumaCenter;
    bool is1Steepest = std::fabs(gradient1) >= std::fabs(gradient2);
    float gradientScaled = 0.25f * glm::max(std::fabs(gradient1), std::fabs(gradient2));

    float lumaLocalAverage = 0.0f;
    if (is1Steepest) {
      stepLength = -stepLength;
      lumaLocalAverage = 0.5f * (luma1 + lumaCenter);
    } else {
      lumaLocalAverage = 0.5f * (luma2 + lumaCenter);
    }

    glm::vec2 currentUv = texCoord;
    if (isHorizontal) {
      currentUv.y += stepLength * 0.5f;
    } else {
      currentUv.x += stepLength * 0.5f;
    }

    glm::vec2 offset = isHorizontal ? glm::vec2(inverseScreenSize.x, 0.0f) : glm::vec2(0.0f, inverseScreenSize.y);
    glm::vec2 uv1 = currentUv - offset * QUALITY(0.f);
    glm::vec2 uv2 = currentUv + offset * QUALITY(0.f);

    float lumaEnd1 = 0.0f;
    float lumaEnd2 = 0.0f;
    bool reached1 = false;
    bool reached2 = false;

    for (int i = 1; i < ITERATIONS; i++) {
      if (!reached1) {
        lumaEnd1 = rgb2luma(glm::vec3(texture(u->u_screenTexture, uv1))) - lumaLocalAverage;
        reached1 = std::fabs(lumaEnd1) >= gradientScaled;
      }
      if (!reached2) {
        lumaEnd2 = rgb2luma(glm::vec3(texture(u->u_screenTexture, uv2))) - lumaLocalAverage;
        reached2 = std::fabs(lumaEnd2) >= gradientScaled;
      }
      if (reached1 && reached2) {
        break;
      }
      if (!reached1) uv1 -= offset * QUALITY(i);
      if (!reached2) uv2 += offset * QUALITY(i);
    }

    float distance1 = isHorizontal ? (texCoord.x - uv1.x) : (texCoord.y - uv1.y);
    float distance2 = isHorizontal ? (uv2.x - texCoord.x) : (uv2.y - texCoord.y);
    bool isDirection1 = distance1 < distance2;
    float distanceFinal = glm::min(distance1, distance2);

    bool isLumaCenterSmaller = lumaCenter < lumaLocalAverage;
    bool correctVariation1 = (lumaEnd1 < 0.0f) != isLumaCenterSmaller;
    bool correctVariation2 = (lumaEnd2 < 0.0f) != isLumaCenterSmaller;
    bool correctVariation = isDirection1 ? correctVariation1 : correctVariation2;

    float edgeLength = (distance1 + distance2);
    float pixelOffset = -distanceFinal / edgeLength + 0.5f;
    float finalOffset = correctVariation ? pixelOffset : 0.0f;

    float lumaAverage = (1.0f / 12.0f) * (2.0f * (lumaDownUp + lumaLeftRight) + lumaLeftCorners + lumaRightCorners);
    float subPixelOffset1 = glm::clamp(std::fabs(lumaAverage - lumaCenter) / lumaRange, 0.0f, 1.0f);
    float subPixelOffset2 = (-2.0f * subPixelOffset1 + 3.0f) * subPixelOffset1 * subPixelOffset1;
    float subPixelOffsetFinal = subPixelOffset2 * subPixelOffset2 * SUBPIXEL_QUALITY;
    finalOffset = glm::max(finalOffset, subPixelOffsetFinal);

    glm::vec2 finalUv = texCoord;
    if (isHorizontal) {
      finalUv.y += finalOffset * stepLength;
    } else {
      finalUv.x += finalOffset * stepLength;
    }
    return glm::vec3(texture(u->u_screenTexture, finalUv));
  }

  void shaderMain() override {
    gl->FragColor = glm::vec4(fxaaAt(v->v_texCoord), 1.f);
  }

  void shaderMainQuad(void *const varyings[4],
                      const glm::vec4 fragCoords[4],
                      bool frontFacing,
                      uint8_t activeMask,
                      glm::vec4 outColors[4],
                      bool outDiscard[4]) override {
    for (int i = 0; i < 4; i++) {
      if (!(activeMask & (1u << i))) continue;
      const auto *var = static_cast<const ShaderVaryings *>(varyings[i]);
      outColors[i] = glm::vec4(fxaaAt(var->v_texCoord), 1.f);
    }
  }
};

}
}
