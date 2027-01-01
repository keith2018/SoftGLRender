/*
 * SoftGLRender
 * @author 	: keith@robot9.me
 *
 */

#pragma once

#include "Base/MemoryUtils.h"
#include "Render/Software/ShaderProgramSoft.h"

namespace SoftGL {

struct Viewport {
  float x = 0.f;
  float y = 0.f;
  float width = 0.f;
  float height = 0.f;
  float minDepth = 0.f;
  float maxDepth = 1.f;

  // ref: https://registry.khronos.org/vulkan/specs/1.0/html/chap24.html#vertexpostproc-viewport
  glm::vec4 innerO = glm::vec4(0.f);
  glm::vec4 innerP = glm::vec4(0.f);

  float absMinDepth = 0.f;
  float absMaxDepth = 1.f;
};

struct VertexHolder {
  bool discard = false;
  size_t index = 0;

  const void *vertex = nullptr;
  float *varyings = nullptr;

  int clipMask = 0;
  float pointSize = 1.f;
  glm::aligned_vec4 clipPos = glm::vec4(0.f);  // clip space position
  glm::aligned_vec4 fragPos = glm::vec4(0.f);  // screen space position

  std::shared_ptr<float> varyingsHolder = nullptr;
};

struct PrimitiveHolder {
  bool discard = false;
  bool frontFacing = true;
  size_t indices[3] = {0, 0, 0};
};

struct TriangleBinData {
  const VertexHolder *vert[3] = {nullptr, nullptr, nullptr};
  bool frontFacing = true;
  int minX = 0;
  int minY = 0;
  int maxX = 0;
  int maxY = 0;
  float x0 = 0.f;
  float y0 = 0.f;
  float db1dx = 0.f;
  float db1dy = 0.f;
  float db2dx = 0.f;
  float db2dy = 0.f;
  bool topLeft0 = true;
  bool topLeft1 = true;
  bool topLeft2 = true;
  glm::aligned_vec4 vertZ = glm::aligned_vec4(0.f);
  glm::aligned_vec4 vertW = glm::aligned_vec4(0.f);
};

class SampleContext {
 public:
  bool inside = false;
  glm::ivec2 fboCoord = glm::ivec2(0);
  glm::aligned_vec4 position = glm::aligned_vec4(0.f);
  glm::aligned_vec4 barycentric = glm::aligned_vec4(0.f);
};

class PixelContext {
 public:
  inline static glm::vec2 *GetSampleLocation4X() {
    static glm::vec2 location_4x[4] = {
        {0.375f, 0.875f},
        {0.875f, 0.625f},
        {0.125f, 0.375f},
        {0.625f, 0.125f},
    };
    return location_4x;
  }

  void InitShadingSample() {
    if (sampleShading->inside) {
      return;
    }
    for (int i = 0; i < sampleSize; i++) {
      if (samples[i].inside) {
        sampleShading = &samples[i];
        break;
      }
    }
  }

 public:
  bool inside = false;
  float *varyingsFrag = nullptr;
  SampleContext samples[5];
  SampleContext *sampleShading = nullptr;
  int sampleSize = 0;
  int sampleCount = 0;
  int coverage = 0;
};

class PixelQuadContext {
 public:
  void SetVaryingsSize(size_t size) {
    if (varyingsAlignedCnt_ != size) {
      varyingsAlignedCnt_ = size;
      if (varyingsAlignedCnt_ > 0) {
        varyingsPool_ = MemoryUtils::makeAlignedBuffer<float>(4 * varyingsAlignedCnt_);
        for (int i = 0; i < 4; i++) {
          pixels[i].varyingsFrag = varyingsPool_.get() + i * varyingsAlignedCnt_;
        }
      } else {
        varyingsPool_ = nullptr;
        for (int i = 0; i < 4; i++) {
          pixels[i].varyingsFrag = nullptr;
        }
      }
    }
  }

  bool CheckInside() const {
    return pixels[0].inside || pixels[1].inside || pixels[2].inside || pixels[3].inside;
  }

 public:
  /**
   *   p2--p3
   *   |   |
   *   p0--p1
   */
  PixelContext pixels[4];

  glm::aligned_vec4 vertPosFlat[4];
  glm::aligned_vec4 vertW = glm::aligned_vec4(0.f, 0.f, 0.f, 1.f);
  const float *vertVaryings[3] = {nullptr, nullptr, nullptr};
  bool frontFacing = true;

  std::shared_ptr<ShaderProgramSoft> shaderProgram = nullptr;

 private:
  size_t varyingsAlignedCnt_ = 0;
  std::shared_ptr<float> varyingsPool_ = nullptr;
};

}
