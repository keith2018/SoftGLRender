/*
 * SoftGLRender
 * @author 	: keith@robot9.me
 *
 */

#include "RendererSoft.h"
#include "Base/SIMD.h"
#include "Base/HashUtils.h"
#include "FramebufferSoft.h"
#include "TextureSoft.h"
#include "UniformSoft.h"
#include "ShaderProgramSoft.h"
#include "VertexSoft.h"
#include "BlendSoft.h"
#include "DepthSoft.h"

namespace SoftGL {

#define RASTER_MULTI_THREAD

// framebuffer
std::shared_ptr<FrameBuffer> RendererSoft::createFrameBuffer(bool offscreen) {
  return std::make_shared<FrameBufferSoft>(offscreen);
}

// texture
std::shared_ptr<Texture> RendererSoft::createTexture(const TextureDesc &desc) {
  switch (desc.format) {
    case TextureFormat_RGBA8:   return std::make_shared<TextureSoft<RGBA>>(desc);
    case TextureFormat_FLOAT32: return std::make_shared<TextureSoft<float>>(desc);
  }
  return nullptr;
}

// vertex
std::shared_ptr<VertexArrayObject> RendererSoft::createVertexArrayObject(const VertexArray &vertexArray) {
  return std::make_shared<VertexArrayObjectSoft>(vertexArray);
}

// shader program
std::shared_ptr<ShaderProgram> RendererSoft::createShaderProgram() {
  return std::make_shared<ShaderProgramSoft>();
}

// pipeline states
std::shared_ptr<PipelineStates> RendererSoft::createPipelineStates(const RenderStates &renderStates) {
  return std::make_shared<PipelineStates>(renderStates);
}

// uniform
std::shared_ptr<UniformBlock> RendererSoft::createUniformBlock(const std::string &name, int size) {
  return std::make_shared<UniformBlockSoft>(name, size);
}

std::shared_ptr<UniformSampler> RendererSoft::createUniformSampler(const std::string &name, const TextureDesc &desc) {
  return std::make_shared<UniformSamplerSoft>(name, desc.type, desc.format);
}

// pipeline
void RendererSoft::beginRenderPass(std::shared_ptr<FrameBuffer> &frameBuffer, const ClearStates &states) {
  fbo_ = dynamic_cast<FrameBufferSoft *>(frameBuffer.get());

  if (!fbo_) {
    return;
  }

  fboColor_ = fbo_->getColorBuffer();
  fboDepth_ = fbo_->getDepthBuffer();

  if (states.colorFlag && fboColor_) {
    RGBA color = RGBA(states.clearColor.r * 255,
                      states.clearColor.g * 255,
                      states.clearColor.b * 255,
                      states.clearColor.a * 255);
    if (fboColor_->multiSample) {
      fboColor_->bufferMs4x->setAll(glm::tvec4<RGBA>(color));
    } else {
      fboColor_->buffer->setAll(color);
    }
  }

  if (states.depthFlag && fboDepth_) {
    if (fboDepth_->multiSample) {
      fboDepth_->bufferMs4x->setAll(glm::tvec4<float>(states.clearDepth));
    } else {
      fboDepth_->buffer->setAll(states.clearDepth);
    }
  }
}

void RendererSoft::setViewPort(int x, int y, int width, int height) {
  viewport_.x = (float) x;
  viewport_.y = (float) y;
  viewport_.width = (float) width;
  viewport_.height = (float) height;

  viewport_.minDepth = 0.f;
  viewport_.maxDepth = 1.f;

  viewport_.absMinDepth = std::min(viewport_.minDepth, viewport_.maxDepth);
  viewport_.absMaxDepth = std::max(viewport_.minDepth, viewport_.maxDepth);

  viewport_.innerO.x = viewport_.x + viewport_.width / 2.f;
  viewport_.innerO.y = viewport_.y + viewport_.height / 2.f;
  viewport_.innerO.z = viewport_.minDepth;
  viewport_.innerO.w = 0.f;

  viewport_.innerP.x = viewport_.width / 2.f;    // divide by 2 in advance
  viewport_.innerP.y = viewport_.height / 2.f;   // divide by 2 in advance
  viewport_.innerP.z = viewport_.maxDepth - viewport_.minDepth;
  viewport_.innerP.w = 1.f;
}

void RendererSoft::setVertexArrayObject(std::shared_ptr<VertexArrayObject> &vao) {
  vao_ = dynamic_cast<VertexArrayObjectSoft *>(vao.get());
}

void RendererSoft::setShaderProgram(std::shared_ptr<ShaderProgram> &program) {
  shaderProgram_ = dynamic_cast<ShaderProgramSoft *>(program.get());
}

void RendererSoft::setShaderResources(std::shared_ptr<ShaderResources> &resources) {
  if (!resources) {
    return;
  }
  if (shaderProgram_) {
    shaderProgram_->bindResources(*resources);
  }
}

void RendererSoft::setPipelineStates(std::shared_ptr<PipelineStates> &states) {
  renderState_ = &states->renderStates;
}

void RendererSoft::draw() {
  if (!fbo_ || !vao_ || !shaderProgram_) {
    return;
  }

  fboColor_ = fbo_->getColorBuffer();
  fboDepth_ = fbo_->getDepthBuffer();
  primitiveType_ = renderState_->primitiveType;

  if (fboColor_) {
    rasterSamples_ = fboColor_->sampleCnt;
  } else if (fboDepth_) {
    rasterSamples_ = fboDepth_->sampleCnt;
  } else {
    rasterSamples_ = 1;
  }

  processVertexShader();
  processPrimitiveAssembly();
  processClipping();
  processPerspectiveDivide();
  processViewportTransform();
  processFaceCulling();
  processRasterization();

  if (fboColor_ && fboColor_->multiSample) {
    multiSampleResolve();
  }
}

void RendererSoft::endRenderPass() {}

void RendererSoft::waitIdle() {}

void RendererSoft::processVertexShader() {
  // init shader varyings
  varyingsCnt_ = shaderProgram_->getShaderVaryingsSize() / sizeof(float);
  varyingsAlignedSize_ = MemoryUtils::alignedSize(varyingsCnt_ * sizeof(float));
  varyingsAlignedCnt_ = varyingsAlignedSize_ / sizeof(float);

  size_t neededVaryings = vao_->vertexCnt * varyingsAlignedCnt_;
  if (neededVaryings > varyingsCap_) {
    varyings_ = MemoryUtils::makeAlignedBuffer<float>(neededVaryings);
    varyingsCap_ = neededVaryings;
  }
  float *varyingBuffer = varyings_.get();

  uint8_t *vertexPtr = vao_->vertexes.data();
  vertexes_.resize(vao_->vertexCnt);
  for (int idx = 0; idx < vao_->vertexCnt; idx++) {
    VertexHolder &holder = vertexes_[idx];
    holder.discard = false;
    holder.index = idx;
    holder.vertex = vertexPtr;
    holder.varyings = (varyingsAlignedSize_ > 0) ? (varyingBuffer + idx * varyingsAlignedCnt_) : nullptr;
    vertexShaderImpl(holder);
    vertexPtr += vao_->vertexStride;
  }
}

void RendererSoft::processPrimitiveAssembly() {
  switch (primitiveType_) {
    case Primitive_POINT:
      processPointAssembly();
      break;
    case Primitive_LINE:
      processLineAssembly();
      break;
    case Primitive_TRIANGLE:
      processPolygonAssembly();
      break;
  }
}

void RendererSoft::processClipping() {
  size_t primitiveCnt = primitives_.size();
  for (int i = 0; i < primitiveCnt; i++) {
    auto &primitive = primitives_[i];
    if (primitive.discard) {
      continue;
    }
    switch (primitiveType_) {
      case Primitive_POINT:
        clippingPoint(primitive);
        break;
      case Primitive_LINE:
        clippingLine(primitive);
        break;
      case Primitive_TRIANGLE:
        // skip clipping if draw triangles with point/line mode
        if (renderState_->polygonMode != PolygonMode_FILL) {
          continue;
        }
        std::vector<PrimitiveHolder> appendPrimitives;
        clippingTriangle(primitive, appendPrimitives);
        primitives_.insert(primitives_.end(), appendPrimitives.begin(), appendPrimitives.end());
        break;
    }
  }

  // set all vertexes discard flag to true
  for (auto &vertex : vertexes_) {
    vertex.discard = true;
  }

  // set discard flag to false base on primitive discard flag
  for (auto &primitive : primitives_) {
    if (primitive.discard) {
      continue;
    }
    switch (primitiveType_) {
      case Primitive_POINT:
        vertexes_[primitive.indices[0]].discard = false;
        break;
      case Primitive_LINE:
        vertexes_[primitive.indices[0]].discard = false;
        vertexes_[primitive.indices[1]].discard = false;
        break;
      case Primitive_TRIANGLE:
        vertexes_[primitive.indices[0]].discard = false;
        vertexes_[primitive.indices[1]].discard = false;
        vertexes_[primitive.indices[2]].discard = false;
        break;
    }
  }
}

void RendererSoft::processPerspectiveDivide() {
  for (auto &vertex : vertexes_) {
    if (vertex.discard) {
      continue;
    }
    perspectiveDivideImpl(vertex);
  }
}

void RendererSoft::processViewportTransform() {
  for (auto &vertex : vertexes_) {
    if (vertex.discard) {
      continue;
    }
    viewportTransformImpl(vertex);
  }
}

void RendererSoft::processFaceCulling() {
  if (primitiveType_ != Primitive_TRIANGLE) {
    return;
  }

  for (auto &triangle : primitives_) {
    if (triangle.discard) {
      continue;
    }

    glm::vec4 &v0 = vertexes_[triangle.indices[0]].fragPos;
    glm::vec4 &v1 = vertexes_[triangle.indices[1]].fragPos;
    glm::vec4 &v2 = vertexes_[triangle.indices[2]].fragPos;

    glm::vec3 n = glm::cross(glm::vec3(v1 - v0), glm::vec3(v2 - v0));
    float area = glm::dot(n, glm::vec3(0, 0, 1));
    triangle.frontFacing = area > 0;

    if (renderState_->cullFace) {
      triangle.discard = !triangle.frontFacing;  // discard back face
    }
  }
}

void RendererSoft::processRasterization() {
  switch (primitiveType_) {
    case Primitive_POINT:
      for (auto &primitive : primitives_) {
        if (primitive.discard) {
          continue;
        }
        auto *vert0 = &vertexes_[primitive.indices[0]];
        rasterizationPoint(vert0, pointSize_);
      }
      break;
    case Primitive_LINE:
      for (auto &primitive : primitives_) {
        if (primitive.discard) {
          continue;
        }
        auto *vert0 = &vertexes_[primitive.indices[0]];
        auto *vert1 = &vertexes_[primitive.indices[1]];
        rasterizationLine(vert0, vert1, renderState_->lineWidth);
      }
      break;
    case Primitive_TRIANGLE:
      if (renderState_->polygonMode == PolygonMode_FILL) {
        size_t ctxCnt = threadPool_.getThreadCnt() + 1;
        threadQuadCtx_.resize(ctxCnt);
        for (auto &ctx : threadQuadCtx_) {
          ctx.SetVaryingsSize(varyingsAlignedCnt_);
          if (fboColor_) {
            ctx.shaderProgram = shaderProgram_->clone();
            ctx.shaderProgram->prepareFragmentShader();

            // setup derivative
            DerivativeContext &df_ctx = ctx.shaderProgram->getShaderBuiltin().dfCtx;
            df_ctx.p0 = ctx.pixels[0].varyingsFrag;
            df_ctx.p1 = ctx.pixels[1].varyingsFrag;
            df_ctx.p2 = ctx.pixels[2].varyingsFrag;
            df_ctx.p3 = ctx.pixels[3].varyingsFrag;
          }
        }
      }
      rasterizationPolygons(primitives_);
      break;
  }
}

void RendererSoft::processFragmentShader(glm::vec4 &screenPos,
                                         bool front_facing,
                                         void *varyings,
                                         ShaderProgramSoft *shader) {
  if (!fboColor_) {
    return;
  }

  auto &builtin = shader->getShaderBuiltin();
  builtin.FragCoord = screenPos;
  builtin.FrontFacing = front_facing;

  shader->bindFragmentShaderVaryings(varyings);
  shader->execFragmentShader();
}

void RendererSoft::processPerSampleOperations(int x, int y, float depth, const glm::vec4 &color, int sample, bool skipDepthTest) {
  // depth test
  if (!skipDepthTest && !processDepthTest(x, y, depth, sample, false)) {
    return;
  }

  if (!fboColor_) {
    return;
  }

  glm::vec4 color_clamp = glm::clamp(color, 0.f, 1.f);

  // color blending
  processColorBlending(x, y, color_clamp, sample);

  // write final color to fbo
  setFrameColor(x, y, color_clamp * 255.f, sample);
}

bool RendererSoft::processDepthTest(int x, int y, float depth, int sample, bool skipWrite) {
  if (!renderState_->depthTest || !fboDepth_) {
    return true;
  }

  // depth clamping
  depth = glm::clamp(depth, viewport_.absMinDepth, viewport_.absMaxDepth);

  // depth comparison
  float *zPtr = getFrameDepth(x, y, sample);
  if (zPtr && DepthTest(depth, *zPtr, renderState_->depthFunc)) {
    // depth attachment writes
    if (!skipWrite && renderState_->depthMask) {
      *zPtr = depth;
    }
    return true;
  }
  return false;
}

void RendererSoft::processColorBlending(int x, int y, glm::vec4 &color, int sample) {
  if (renderState_->blend) {
    glm::vec4 &srcColor = color;
    glm::vec4 dstColor = glm::vec4(0.f);
    auto *ptr = getFrameColor(x, y, sample);
    if (ptr) {
      dstColor = glm::vec4(*ptr) / 255.f;
    }
    color = calcBlendColor(srcColor, dstColor, renderState_->blendParams);
  }
}

void RendererSoft::processPointAssembly() {
  primitives_.resize(vao_->indicesCnt);
  for (int idx = 0; idx < primitives_.size(); idx++) {
    auto &point = primitives_[idx];
    point.indices[0] = vao_->indices[idx];
    point.discard = false;
  }
}

void RendererSoft::processLineAssembly() {
  primitives_.resize(vao_->indicesCnt / 2);
  for (int idx = 0; idx < primitives_.size(); idx++) {
    auto &line = primitives_[idx];
    line.indices[0] = vao_->indices[idx * 2];
    line.indices[1] = vao_->indices[idx * 2 + 1];
    line.discard = false;
  }
}

void RendererSoft::processPolygonAssembly() {
  primitives_.resize(vao_->indicesCnt / 3);
  for (int idx = 0; idx < primitives_.size(); idx++) {
    auto &triangle = primitives_[idx];
    triangle.indices[0] = vao_->indices[idx * 3];
    triangle.indices[1] = vao_->indices[idx * 3 + 1];
    triangle.indices[2] = vao_->indices[idx * 3 + 2];
    triangle.discard = false;
  }
}

void RendererSoft::clippingPoint(PrimitiveHolder &point) {
  point.discard = (vertexes_[point.indices[0]].clipMask != 0);
}

void RendererSoft::clippingLine(PrimitiveHolder &line, bool postVertexProcess) {
  VertexHolder *v0 = &vertexes_[line.indices[0]];
  VertexHolder *v1 = &vertexes_[line.indices[1]];
  auto clipMaskV0 = v0->clipMask;
  auto clipMaskV1 = v1->clipMask;
  auto clipPosV0 = v0->clipPos;
  auto clipPosV1 = v1->clipPos;

  bool fullClip = false;
  float t0 = 0.f;
  float t1 = 1.f;

  int mask = clipMaskV0 | clipMaskV1;
  if (mask != 0) {
    for (int i = 0; i < 6; i++) {
      if (mask & FrustumClipMaskArray[i]) {
        float d0 = glm::dot(FrustumClipPlane[i], clipPosV0);
        float d1 = glm::dot(FrustumClipPlane[i], clipPosV1);

        if (d0 < 0 && d1 < 0) {
          fullClip = true;
          break;
        } else if (d0 < 0) {
          float t = -d0 / (d1 - d0);
          t0 = std::max(t0, t);
        } else {
          float t = d0 / (d0 - d1);
          t1 = std::min(t1, t);
        }
      }
    }
  }

  if (fullClip) {
    line.discard = true;
    return;
  }

  if (clipMaskV0) {
    line.indices[0] = clippingNewVertex(line.indices[0], line.indices[1], t0, postVertexProcess);
  }
  if (clipMaskV1) {
    line.indices[1] = clippingNewVertex(line.indices[0], line.indices[1], t1, postVertexProcess);
  }
}

void RendererSoft::clippingTriangle(PrimitiveHolder &triangle, std::vector<PrimitiveHolder> &appendPrimitives) {
  auto *v0 = &vertexes_[triangle.indices[0]];
  auto *v1 = &vertexes_[triangle.indices[1]];
  auto *v2 = &vertexes_[triangle.indices[2]];

  int mask = v0->clipMask | v1->clipMask | v2->clipMask;
  if (mask == 0) {
    return;
  }

  bool fullClip = false;
  std::vector<size_t> indicesIn;
  std::vector<size_t> indicesOut;

  indicesIn.push_back(v0->index);
  indicesIn.push_back(v1->index);
  indicesIn.push_back(v2->index);

  for (int planeIdx = 0; planeIdx < 6; planeIdx++) {
    if (mask & FrustumClipMaskArray[planeIdx]) {
      if (indicesIn.size() < 3) {
        fullClip = true;
        break;
      }
      indicesOut.clear();
      size_t idxPre = indicesIn[0];
      float dPre = glm::dot(FrustumClipPlane[planeIdx], vertexes_[idxPre].clipPos);

      indicesIn.push_back(idxPre);
      for (int i = 1; i < indicesIn.size(); i++) {
        size_t idx = indicesIn[i];
        float d = glm::dot(FrustumClipPlane[planeIdx], vertexes_[idx].clipPos);

        if (dPre >= 0) {
          indicesOut.push_back(idxPre);
        }

        if (std::signbit(dPre) != std::signbit(d)) {
          float t = d < 0 ? dPre / (dPre - d) : -dPre / (d - dPre);
          // create new vertex
          auto vertIdx = clippingNewVertex(idxPre, idx, t);
          indicesOut.push_back(vertIdx);
        }

        idxPre = idx;
        dPre = d;
      }

      std::swap(indicesIn, indicesOut);
    }
  }

  if (fullClip || indicesIn.empty()) {
    triangle.discard = true;
    return;
  }

  triangle.indices[0] = indicesIn[0];
  triangle.indices[1] = indicesIn[1];
  triangle.indices[2] = indicesIn[2];

  for (int i = 3; i < indicesIn.size(); i++) {
    appendPrimitives.emplace_back();
    PrimitiveHolder &ph = appendPrimitives.back();
    ph.discard = false;
    ph.indices[0] = indicesIn[0];
    ph.indices[1] = indicesIn[i - 1];
    ph.indices[2] = indicesIn[i];
    ph.frontFacing = triangle.frontFacing;
  }
}

void RendererSoft::rasterizationPolygons(std::vector<PrimitiveHolder> &primitives) {
  switch (renderState_->polygonMode) {
    case PolygonMode_POINT:
      rasterizationPolygonsPoint(primitives);
      break;
    case PolygonMode_LINE:
      rasterizationPolygonsLine(primitives);
      break;
    case PolygonMode_FILL:
      rasterizationPolygonsTriangle(primitives);
      break;
  }
}

void RendererSoft::rasterizationPolygonsPoint(std::vector<PrimitiveHolder> &primitives) {
  for (auto &triangle : primitives) {
    if (triangle.discard) {
      continue;
    }
    for (size_t idx : triangle.indices) {
      PrimitiveHolder point;
      point.discard = false;
      point.frontFacing = triangle.frontFacing;
      point.indices[0] = idx;

      // clipping
      clippingPoint(point);
      if (point.discard) {
        continue;
      }

      // rasterization
      rasterizationPoint(&vertexes_[point.indices[0]], pointSize_);
    }
  }
}

void RendererSoft::rasterizationPolygonsLine(std::vector<PrimitiveHolder> &primitives) {
  for (auto &triangle : primitives) {
    if (triangle.discard) {
      continue;
    }
    for (size_t i = 0; i < 3; i++) {
      PrimitiveHolder line;
      line.discard = false;
      line.frontFacing = triangle.frontFacing;
      line.indices[0] = triangle.indices[i];
      line.indices[1] = triangle.indices[(i + 1) % 3];

      // clipping
      clippingLine(line, true);
      if (line.discard) {
        continue;
      }

      // rasterization
      rasterizationLine(&vertexes_[line.indices[0]],
                        &vertexes_[line.indices[1]],
                        renderState_->lineWidth);
    }
  }
}

void RendererSoft::rasterizationPolygonsTriangle(std::vector<PrimitiveHolder> &primitives) {
  int vpW = (int) viewport_.width;
  int vpH = (int) viewport_.height;
  if (vpW <= 0 || vpH <= 0) {
    return;
  }

  int tileSize = rasterBlockSize_;
  const size_t targetTiles = std::max<size_t>(16, (threadPool_.getThreadCnt() + 1) * 2);
  while (tileSize > 2) {
    int cols = (vpW + tileSize - 1) / tileSize;
    int rows = (vpH + tileSize - 1) / tileSize;
    if ((size_t) cols * (size_t) rows >= targetTiles) {
      break;
    }
    tileSize >>= 1;
  }
  int tileCols = (vpW + tileSize - 1) / tileSize;
  int tileRows = (vpH + tileSize - 1) / tileSize;
  int tileCnt = tileCols * tileRows;

  if ((int) tileBins_.size() < tileCnt) {
    tileBins_.resize(tileCnt);
  }
  for (int t = 0; t < tileCnt; t++) {
    tileBins_[t].clear();
  }
  binTriangles_.clear();
  activeTiles_.clear();

  for (auto &triangle : primitives) {
    if (triangle.discard) {
      continue;
    }

    const VertexHolder *v0 = &vertexes_[triangle.indices[0]];
    const VertexHolder *v1 = &vertexes_[triangle.indices[1]];
    const VertexHolder *v2 = &vertexes_[triangle.indices[2]];

    const glm::aligned_vec4 &p0 = v0->fragPos;
    const glm::aligned_vec4 &p1 = v1->fragPos;
    const glm::aligned_vec4 &p2 = v2->fragPos;

    float area = (p2.x - p0.x) * (p1.y - p0.y) - (p1.x - p0.x) * (p2.y - p0.y);
    if (std::abs(area) < FLT_EPSILON) {
      continue;
    }

    float fMinX = std::max(std::min(std::min(p0.x, p1.x), p2.x) - 0.5f, 0.f);
    float fMinY = std::max(std::min(std::min(p0.y, p1.y), p2.y) - 0.5f, 0.f);
    float fMaxX = std::min(std::max(std::max(p0.x, p1.x), p2.x) + 0.5f, (float) (vpW - 1));
    float fMaxY = std::min(std::max(std::max(p0.y, p1.y), p2.y) + 0.5f, (float) (vpH - 1));
    if (fMinX > fMaxX || fMinY > fMaxY) {
      continue;
    }

    int minX = (int) std::floor(fMinX);
    int minY = (int) std::floor(fMinY);
    int maxX = std::min((int) std::ceil(fMaxX), vpW - 1);
    int maxY = std::min((int) std::ceil(fMaxY), vpH - 1);

    float invArea = 1.f / area;
    TriangleBinData bin;
    bin.vert[0] = v0;
    bin.vert[1] = v1;
    bin.vert[2] = v2;
    bin.frontFacing = triangle.frontFacing;
    bin.minX = minX;
    bin.minY = minY;
    bin.maxX = maxX;
    bin.maxY = maxY;
    bin.x0 = p0.x;
    bin.y0 = p0.y;
    bin.db1dx = (p0.y - p2.y) * invArea;
    bin.db1dy = (p2.x - p0.x) * invArea;
    bin.db2dx = (p1.y - p0.y) * invArea;
    bin.db2dy = (p0.x - p1.x) * invArea;
    bin.vertZ = {p0.z, p1.z, p2.z, 0.f};
    bin.vertW = {p0.w, p1.w, p2.w, 0.f};

    uint32_t triIdx = (uint32_t) binTriangles_.size();
    binTriangles_.push_back(bin);

    int tx0 = minX / tileSize;
    int tx1 = maxX / tileSize;
    int ty0 = minY / tileSize;
    int ty1 = maxY / tileSize;

    if (tx0 == tx1 && ty0 == ty1) {
      tileBins_[ty0 * tileCols + tx0].push_back(triIdx);
    } else {
      float db0dx = -(bin.db1dx + bin.db2dx);
      float db0dy = -(bin.db1dy + bin.db2dy);
      for (int ty = ty0; ty <= ty1; ty++) {
        float ry0 = (float) (ty * tileSize) - bin.y0;
        float ry1 = (float) ((ty + 1) * tileSize) - bin.y0;
        float maxB0y = (db0dy > 0.f ? ry1 : ry0) * db0dy;
        float maxB1y = (bin.db1dy > 0.f ? ry1 : ry0) * bin.db1dy;
        float maxB2y = (bin.db2dy > 0.f ? ry1 : ry0) * bin.db2dy;
        int rowBase = ty * tileCols;
        for (int tx = tx0; tx <= tx1; tx++) {
          float rx0 = (float) (tx * tileSize) - bin.x0;
          float rx1 = (float) ((tx + 1) * tileSize) - bin.x0;
          float maxB0 = 1.f + (db0dx > 0.f ? rx1 : rx0) * db0dx + maxB0y;
          float maxB1 = (bin.db1dx > 0.f ? rx1 : rx0) * bin.db1dx + maxB1y;
          float maxB2 = (bin.db2dx > 0.f ? rx1 : rx0) * bin.db2dx + maxB2y;
          if (maxB0 < -1e-5f || maxB1 < -1e-5f || maxB2 < -1e-5f) {
            continue;
          }
          tileBins_[rowBase + tx].push_back(triIdx);
        }
      }
    }
  }

  for (int t = 0; t < tileCnt; t++) {
    if (!tileBins_[t].empty()) {
      activeTiles_.push_back(t);
    }
  }

  if (activeTiles_.empty()) {
    return;
  }

#ifdef RASTER_MULTI_THREAD
  threadPool_.parallelFor(activeTiles_.size(), [this, tileCols, tileSize](size_t taskIdx, size_t threadId) {
    rasterizationTile(activeTiles_[taskIdx], tileCols, tileSize, threadQuadCtx_[threadId]);
  });
#else
  for (int tileIdx : activeTiles_) {
    rasterizationTile(tileIdx, tileCols, tileSize, threadQuadCtx_[0]);
  }
#endif
}

void RendererSoft::rasterizationPoint(VertexHolder *v, float pointSize) {
  if (!fboColor_) {
    return;
  }

  float left = v->fragPos.x - pointSize / 2.f + 0.5f;
  float right = left + pointSize;
  float top = v->fragPos.y - pointSize / 2.f + 0.5f;
  float bottom = top + pointSize;

  glm::vec4 &screenPos = v->fragPos;
  for (int x = (int) left; x < (int) right; x++) {
    for (int y = (int) top; y < (int) bottom; y++) {
      screenPos.x = (float) x;
      screenPos.y = (float) y;
      processFragmentShader(screenPos, true, v->varyings, shaderProgram_);
      auto &builtIn = shaderProgram_->getShaderBuiltin();
      if (!builtIn.discard) {
        // TODO MSAA
        for (int idx = 0; idx < rasterSamples_; idx++) {
          processPerSampleOperations(x, y, screenPos.z, builtIn.FragColor, idx);
        }
      }
    }
  }
}

void RendererSoft::rasterizationLine(VertexHolder *v0, VertexHolder *v1, float lineWidth) {
  // TODO diamond-exit rule
  int x0 = (int) v0->fragPos.x, y0 = (int) v0->fragPos.y;
  int x1 = (int) v1->fragPos.x, y1 = (int) v1->fragPos.y;

  float z0 = v0->fragPos.z;
  float z1 = v1->fragPos.z;

  float w0 = v0->fragPos.w;
  float w1 = v1->fragPos.w;

  bool steep = false;
  if (std::abs(x0 - x1) < std::abs(y0 - y1)) {
    std::swap(x0, y0);
    std::swap(x1, y1);
    steep = true;
  }

  const float *varyingsIn[2] = {v0->varyings, v1->varyings};

  if (x0 > x1) {
    std::swap(x0, x1);
    std::swap(y0, y1);
    std::swap(z0, z1);
    std::swap(w0, w1);
    std::swap(varyingsIn[0], varyingsIn[1]);
  }
  int dx = x1 - x0;
  int dy = y1 - y0;

  int error = 0;
  int dError = 2 * std::abs(dy);

  int y = y0;

  auto varyings = MemoryUtils::makeBuffer<float>(varyingsCnt_);
  VertexHolder pt{};
  pt.varyings = varyings.get();

  float t = 0;
  for (int x = x0; x <= x1; x++) {
    t = (float) (x - x0) / (float) dx;
    pt.fragPos = glm::vec4(x, y, glm::mix(z0, z1, t), glm::mix(w0, w1, t));
    if (steep) {
      std::swap(pt.fragPos.x, pt.fragPos.y);
    }
    interpolateLinear(pt.varyings, varyingsIn, varyingsCnt_, t);
    rasterizationPoint(&pt, lineWidth);

    error += dError;
    if (error > dx) {
      y += (y1 > y0 ? 1 : -1);
      error -= 2 * dx;
    }
  }
}

void RendererSoft::rasterizationTile(int tileIdx, int tileCols, int tileSize, PixelQuadContext &pixelQuad) {
  // TODO top-left rule
  int tx = tileIdx % tileCols;
  int ty = tileIdx / tileCols;
  int tileMinX = tx * tileSize;
  int tileMinY = ty * tileSize;
  int tileMaxX = std::min(tileMinX + tileSize - 1, (int) viewport_.width - 1);
  int tileMaxY = std::min(tileMinY + tileSize - 1, (int) viewport_.height - 1);

  const auto &triList = tileBins_[tileIdx];
  for (uint32_t triIdx : triList) {
    const TriangleBinData &tri = binTriangles_[triIdx];
    int startX = std::max(tileMinX, tri.minX) & ~1;
    int startY = std::max(tileMinY, tri.minY) & ~1;
    int endX = std::min(tileMaxX, tri.maxX);
    int endY = std::min(tileMaxY, tri.maxY);
    if (startX > endX || startY > endY) {
      continue;
    }

    const float db1dx = tri.db1dx;
    const float db1dy = tri.db1dy;
    const float db2dx = tri.db2dx;
    const float db2dy = tri.db2dy;
    const float db1dx2 = db1dx * 2.f;
    const float db2dx2 = db2dx * 2.f;
    const float db1dy2 = db1dy * 2.f;
    const float db2dy2 = db2dy * 2.f;

    if (rasterSamples_ == 1) {
      float rowB1 = ((float) startX + 0.5f - tri.x0) * db1dx + ((float) startY + 0.5f - tri.y0) * db1dy;
      float rowB2 = ((float) startX + 0.5f - tri.x0) * db2dx + ((float) startY + 0.5f - tri.y0) * db2dy;

      if (!fboColor_) {
        const float z0 = tri.vertZ.x;
        const float z1 = tri.vertZ.y;
        const float z2 = tri.vertZ.z;
        const float minZ = viewport_.absMinDepth;
        const float maxZ = viewport_.absMaxDepth;

        for (int y = startY; y <= endY; y += 2) {
          float b1 = rowB1;
          float b2 = rowB2;
          for (int x = startX; x <= endX; x += 2) {
            float p0_b1 = b1, p0_b2 = b2, p0_b0 = 1.f - p0_b1 - p0_b2;
            float p1_b1 = b1 + db1dx, p1_b2 = b2 + db2dx, p1_b0 = 1.f - p1_b1 - p1_b2;
            float p2_b1 = b1 + db1dy, p2_b2 = b2 + db2dy, p2_b0 = 1.f - p2_b1 - p2_b2;
            float p3_b1 = p1_b1 + db1dy, p3_b2 = p1_b2 + db2dy, p3_b0 = 1.f - p3_b1 - p3_b2;

            if (p0_b0 >= 0.f && p0_b1 >= 0.f && p0_b2 >= 0.f) {
              float z = p0_b0 * z0 + p0_b1 * z1 + p0_b2 * z2;
              if (z >= minZ && z <= maxZ) {
                processDepthTest(x, y, z, 0, false);
              }
            }
            if (p1_b0 >= 0.f && p1_b1 >= 0.f && p1_b2 >= 0.f) {
              float z = p1_b0 * z0 + p1_b1 * z1 + p1_b2 * z2;
              if (z >= minZ && z <= maxZ) {
                processDepthTest(x + 1, y, z, 0, false);
              }
            }
            if (p2_b0 >= 0.f && p2_b1 >= 0.f && p2_b2 >= 0.f) {
              float z = p2_b0 * z0 + p2_b1 * z1 + p2_b2 * z2;
              if (z >= minZ && z <= maxZ) {
                processDepthTest(x, y + 1, z, 0, false);
              }
            }
            if (p3_b0 >= 0.f && p3_b1 >= 0.f && p3_b2 >= 0.f) {
              float z = p3_b0 * z0 + p3_b1 * z1 + p3_b2 * z2;
              if (z >= minZ && z <= maxZ) {
                processDepthTest(x + 1, y + 1, z, 0, false);
              }
            }
            b1 += db1dx2;
            b2 += db2dx2;
          }
          rowB1 += db1dy2;
          rowB2 += db2dy2;
        }
        continue;
      }

      pixelQuad.frontFacing = tri.frontFacing;
      pixelQuad.vertPosFlat[2] = tri.vertZ;
      pixelQuad.vertPosFlat[3] = tri.vertW;
      pixelQuad.vertW = tri.vertW;
      pixelQuad.vertVaryings[0] = tri.vert[0]->varyings;
      pixelQuad.vertVaryings[1] = tri.vert[1]->varyings;
      pixelQuad.vertVaryings[2] = tri.vert[2]->varyings;

      for (int i = 0; i < 4; i++) {
        auto &px = pixelQuad.pixels[i];
        px.sampleCount = 1;
        px.sampleSize = 1;
        px.coverage = 1;
        px.sampleShading = &px.samples[0];
      }

      for (int y = startY; y <= endY; y += 2) {
        float b1 = rowB1;
        float b2 = rowB2;
        for (int x = startX; x <= endX; x += 2) {
          float p0_b1 = b1, p0_b2 = b2, p0_b0 = 1.f - p0_b1 - p0_b2;
          float p1_b1 = b1 + db1dx, p1_b2 = b2 + db2dx, p1_b0 = 1.f - p1_b1 - p1_b2;
          float p2_b1 = b1 + db1dy, p2_b2 = b2 + db2dy, p2_b0 = 1.f - p2_b1 - p2_b2;
          float p3_b1 = p1_b1 + db1dy, p3_b2 = p1_b2 + db2dy, p3_b0 = 1.f - p3_b1 - p3_b2;

          bool in0 = (p0_b0 >= 0.f && p0_b1 >= 0.f && p0_b2 >= 0.f);
          bool in1 = (p1_b0 >= 0.f && p1_b1 >= 0.f && p1_b2 >= 0.f);
          bool in2 = (p2_b0 >= 0.f && p2_b1 >= 0.f && p2_b2 >= 0.f);
          bool in3 = (p3_b0 >= 0.f && p3_b1 >= 0.f && p3_b2 >= 0.f);

          if (in0 || in1 || in2 || in3) {
            auto setPixel = [&](int idx, int px, int py, bool inside, float bc0, float bc1, float bc2) {
              auto &p = pixelQuad.pixels[idx];
              p.inside = inside;
              auto &s = p.samples[0];
              s.inside = inside;
              s.fboCoord = glm::ivec2(px, py);
              s.position = glm::aligned_vec4((float) px + 0.5f, (float) py + 0.5f, 0.f, 0.f);
              s.barycentric = glm::aligned_vec4(bc0, bc1, bc2, 0.f);
            };
            setPixel(0, x, y, in0, p0_b0, p0_b1, p0_b2);
            setPixel(1, x + 1, y, in1, p1_b0, p1_b1, p1_b2);
            setPixel(2, x, y + 1, in2, p2_b0, p2_b1, p2_b2);
            setPixel(3, x + 1, y + 1, in3, p3_b0, p3_b1, p3_b2);
            shadePixelQuad(pixelQuad);
          }

          b1 += db1dx2;
          b2 += db2dx2;
        }
        rowB1 += db1dy2;
        rowB2 += db2dy2;
      }
    } else {
      pixelQuad.frontFacing = tri.frontFacing;
      pixelQuad.vertPosFlat[2] = tri.vertZ;
      pixelQuad.vertPosFlat[3] = tri.vertW;
      pixelQuad.vertW = tri.vertW;
      pixelQuad.vertVaryings[0] = tri.vert[0]->varyings;
      pixelQuad.vertVaryings[1] = tri.vert[1]->varyings;
      pixelQuad.vertVaryings[2] = tri.vert[2]->varyings;

      const glm::vec2 *loc4x = PixelContext::GetSampleLocation4X();
      float offB1[5], offB2[5];
      for (int s = 0; s < 4; s++) {
        offB1[s] = loc4x[s].x * db1dx + loc4x[s].y * db1dy;
        offB2[s] = loc4x[s].x * db2dx + loc4x[s].y * db2dy;
      }
      offB1[4] = 0.5f * db1dx + 0.5f * db1dy;
      offB2[4] = 0.5f * db2dx + 0.5f * db2dy;

      float rowB1 = ((float) startX - tri.x0) * db1dx + ((float) startY - tri.y0) * db1dy;
      float rowB2 = ((float) startX - tri.x0) * db2dx + ((float) startY - tri.y0) * db2dy;

      for (int y = startY; y <= endY; y += 2) {
        float b1 = rowB1;
        float b2 = rowB2;
        for (int x = startX; x <= endX; x += 2) {
          float quadB1[4] = {b1, b1 + db1dx, b1 + db1dy, b1 + db1dx + db1dy};
          float quadB2[4] = {b2, b2 + db2dx, b2 + db2dy, b2 + db2dx + db2dy};
          int quadX[4] = {x, x + 1, x, x + 1};
          int quadY[4] = {y, y, y + 1, y + 1};

          bool anyInside = false;
          for (int pIdx = 0; pIdx < 4; pIdx++) {
            auto &pixel = pixelQuad.pixels[pIdx];
            pixel.sampleCount = rasterSamples_;
            pixel.sampleSize = 5;
            pixel.coverage = 0;
            int px = quadX[pIdx];
            int py = quadY[pIdx];
            for (int s = 0; s < 5; s++) {
              float sb1 = quadB1[pIdx] + offB1[s];
              float sb2 = quadB2[pIdx] + offB2[s];
              float sb0 = 1.f - sb1 - sb2;
              bool sIn = (sb0 >= 0.f && sb1 >= 0.f && sb2 >= 0.f);
              auto &sample = pixel.samples[s];
              sample.inside = sIn;
              sample.fboCoord = glm::ivec2(px, py);
              sample.position = glm::aligned_vec4(
                  (float) px + (s < 4 ? loc4x[s].x : 0.5f),
                  (float) py + (s < 4 ? loc4x[s].y : 0.5f),
                  0.f, 0.f);
              sample.barycentric = glm::aligned_vec4(sb0, sb1, sb2, 0.f);
              if (s < 4 && sIn) {
                pixel.coverage++;
              }
            }
            pixel.inside = pixel.coverage > 0;
            pixel.sampleShading = &pixel.samples[4];
            pixel.InitShadingSample();
            if (pixel.inside) {
              anyInside = true;
            }
          }

          if (anyInside) {
            shadePixelQuad(pixelQuad);
          }

          b1 += db1dx2;
          b2 += db2dx2;
        }
        rowB1 += db1dy2;
        rowB2 += db2dy2;
      }
    }
  }
}

void RendererSoft::shadePixelQuad(PixelQuadContext &quad) {
  // depth-only fast path (e.g. shadow map pass with MSAA)
  if (!fboColor_) {
    for (auto &pixel : quad.pixels) {
      if (!pixel.inside) {
        continue;
      }
      int cnt = pixel.sampleCount > 1 ? pixel.sampleCount : 1;
      for (int idx = 0; idx < cnt; idx++) {
        auto &sample = pixel.samples[idx];
        if (!sample.inside) {
          continue;
        }
        sample.position.z = glm::dot(sample.barycentric, quad.vertPosFlat[2]);
        if (sample.position.z < viewport_.absMinDepth || sample.position.z > viewport_.absMaxDepth) {
          continue;
        }
        processDepthTest(sample.fboCoord.x, sample.fboCoord.y, sample.position.z, idx, false);
      }
    }
    return;
  }

  for (auto &pixel : quad.pixels) {
    for (int i = 0; i < pixel.sampleSize; i++) {
      auto &sample = pixel.samples[i];
      if (!sample.inside) {
        continue;
      }

      // interpolate z, w
      sample.position.z = glm::dot(sample.barycentric, quad.vertPosFlat[2]);
      sample.position.w = glm::dot(sample.barycentric, quad.vertPosFlat[3]);

      // depth clipping
      if (sample.position.z < viewport_.absMinDepth || sample.position.z > viewport_.absMaxDepth) {
        sample.inside = false;
      }

      // barycentric correction
      sample.barycentric *= (1.f / sample.position.w * quad.vertW);
    }
  }

  // early z
  const bool earlyZActive = earlyZ_ && renderState_->depthTest;
  if (earlyZActive) {
    if (!earlyZTest(quad)) {
      return;
    }
  }

  // varying interpolate
  // note: all quad pixels should perform varying interpolate to enable varying partial derivative
  for (auto &pixel : quad.pixels) {
    interpolateBarycentric((float *) pixel.varyingsFrag,
                           quad.vertVaryings,
                           varyingsCnt_,
                           pixel.sampleShading->barycentric);
  }

  // pixel shading (4-wide quad SIMD fast path when shader supports it)
  auto *shader = quad.shaderProgram.get();
  if (shader->supportsQuadShading()) {
    uint8_t activeMask = 0;
    void *varyingsPtr[4];
    glm::vec4 fragCoords[4];
    for (int i = 0; i < 4; i++) {
      auto &pixel = quad.pixels[i];
      varyingsPtr[i] = pixel.varyingsFrag;
      fragCoords[i] = pixel.sampleShading->position;
      if (pixel.inside) {
        activeMask |= (uint8_t) (1u << i);
      }
    }

    glm::vec4 outColors[4];
    bool outDiscard[4] = {false, false, false, false};
    shader->execFragmentQuad(varyingsPtr, fragCoords, quad.frontFacing, activeMask, outColors, outDiscard);

    for (int i = 0; i < 4; i++) {
      auto &pixel = quad.pixels[i];
      if (!pixel.inside || outDiscard[i]) {
        continue;
      }
      if (pixel.sampleCount > 1) {
        for (int idx = 0; idx < pixel.sampleCount; idx++) {
          auto &sample = pixel.samples[idx];
          if (!sample.inside) {
            continue;
          }
          processPerSampleOperations(sample.fboCoord.x, sample.fboCoord.y, sample.position.z, outColors[i], idx, earlyZActive);
        }
      } else {
        auto &sample = *pixel.sampleShading;
        processPerSampleOperations(sample.fboCoord.x, sample.fboCoord.y, sample.position.z, outColors[i], 0, earlyZActive);
      }
    }
    return;
  }

  for (auto &pixel : quad.pixels) {
    if (!pixel.inside) {
      continue;
    }

    // fragment shader
    processFragmentShader(pixel.sampleShading->position,
                          quad.frontFacing,
                          pixel.varyingsFrag,
                          shader);

    // sample coverage
    auto &builtIn = shader->getShaderBuiltin();

    // per-sample operations
    if (pixel.sampleCount > 1) {
      for (int idx = 0; idx < pixel.sampleCount; idx++) {
        auto &sample = pixel.samples[idx];
        if (!sample.inside) {
          continue;
        }
        processPerSampleOperations(sample.fboCoord.x, sample.fboCoord.y, sample.position.z, builtIn.FragColor, idx, earlyZActive);
      }
    } else {
      auto &sample = *pixel.sampleShading;
      processPerSampleOperations(sample.fboCoord.x, sample.fboCoord.y, sample.position.z, builtIn.FragColor, 0, earlyZActive);
    }
  }
}

bool RendererSoft::earlyZTest(PixelQuadContext &quad) {
  for (auto &pixel : quad.pixels) {
    if (!pixel.inside) {
      continue;
    }
    if (pixel.sampleCount > 1) {
      bool inside = false;
      for (int idx = 0; idx < pixel.sampleCount; idx++) {
        auto &sample = pixel.samples[idx];
        if (!sample.inside) {
          continue;
        }
        sample.inside = processDepthTest(sample.fboCoord.x, sample.fboCoord.y, sample.position.z, idx, false);
        if (sample.inside) {
          inside = true;
        }
      }
      pixel.inside = inside;
    } else {
      auto &sample = *pixel.sampleShading;
      sample.inside = processDepthTest(sample.fboCoord.x, sample.fboCoord.y, sample.position.z, 0, false);
      pixel.inside = sample.inside;
    }
  }
  return quad.CheckInside();
}

void RendererSoft::multiSampleResolve() {
  if (!fboColor_->buffer) {
    fboColor_->buffer = Buffer<RGBA>::makeDefault(fboColor_->width, fboColor_->height);
  }

  auto *srcPtr = fboColor_->bufferMs4x->getRawDataPtr();
  auto *dstPtr = fboColor_->buffer->getRawDataPtr();
  size_t width = fboColor_->width;
  size_t height = fboColor_->height;
  int sampleCnt = fboColor_->sampleCnt;
  float invSampleCnt = 1.f / (float) sampleCnt;

  auto resolveRow = [srcPtr, dstPtr, width, sampleCnt, invSampleCnt](size_t row, size_t /*threadId*/) {
    auto *src = srcPtr + row * width;
    auto *dst = dstPtr + row * width;
    for (size_t idx = 0; idx < width; idx++) {
      glm::vec4 color(0.f);
      for (int i = 0; i < sampleCnt; i++) {
        color += (glm::vec4) (*src)[i];
      }
      *dst = color * invSampleCnt;
      src++;
      dst++;
    }
  };

#ifdef RASTER_MULTI_THREAD
  threadPool_.parallelFor(height, resolveRow);
#else
  for (size_t row = 0; row < height; row++) {
    resolveRow(row, 0);
  }
#endif
}

RGBA *RendererSoft::getFrameColor(int x, int y, int sample) {
  if (!fboColor_) {
    return nullptr;
  }

  RGBA *ptr = nullptr;
  if (fboColor_->multiSample) {
    auto *ptrMs = fboColor_->bufferMs4x->get(x, y);
    if (ptrMs) {
      ptr = (RGBA *) ptrMs + sample;
    }
  } else {
    ptr = fboColor_->buffer->get(x, y);
  }

  return ptr;
}

float *RendererSoft::getFrameDepth(int x, int y, int sample) {
  if (!fboDepth_) {
    return nullptr;
  }

  float *depthPtr = nullptr;
  if (fboDepth_->multiSample) {
    auto *ptr = fboDepth_->bufferMs4x->get(x, y);
    if (ptr) {
      depthPtr = &ptr->x + sample;
    }
  } else {
    depthPtr = fboDepth_->buffer->get(x, y);
  }
  return depthPtr;
}

void RendererSoft::setFrameColor(int x, int y, const RGBA &color, int sample) {
  RGBA *ptr = getFrameColor(x, y, sample);
  if (ptr) {
    *ptr = color;
  }
}

size_t RendererSoft::clippingNewVertex(size_t idx0, size_t idx1, float t, bool postVertexProcess) {
  vertexes_.emplace_back();
  VertexHolder &vh = vertexes_.back();
  vh.discard = false;
  vh.index = vertexes_.size() - 1;
  interpolateVertex(vh, vertexes_[idx0], vertexes_[idx1], t);

  if (postVertexProcess) {
    perspectiveDivideImpl(vh);
    viewportTransformImpl(vh);
  }

  return vh.index;
}

void RendererSoft::vertexShaderImpl(VertexHolder &vertex) {
  shaderProgram_->bindVertexAttributes(vertex.vertex);
  shaderProgram_->bindVertexShaderVaryings(vertex.varyings);
  shaderProgram_->execVertexShader();

  pointSize_ = shaderProgram_->getShaderBuiltin().PointSize;
  vertex.clipPos = shaderProgram_->getShaderBuiltin().Position;
  vertex.clipMask = countFrustumClipMask(vertex.clipPos);
}

void RendererSoft::perspectiveDivideImpl(VertexHolder &vertex) {
  vertex.fragPos = vertex.clipPos;
  auto &pos = vertex.fragPos;
  float invW = 1.f / pos.w;
  pos *= invW;
  pos.w = invW;
}

void RendererSoft::viewportTransformImpl(VertexHolder &vertex) {
  vertex.fragPos *= viewport_.innerP;
  vertex.fragPos += viewport_.innerO;
}

int RendererSoft::countFrustumClipMask(glm::vec4 &clipPos) {
  int mask = 0;
  if (clipPos.w < clipPos.x) mask |= FrustumClipMask::POSITIVE_X;
  if (clipPos.w < -clipPos.x) mask |= FrustumClipMask::NEGATIVE_X;
  if (clipPos.w < clipPos.y) mask |= FrustumClipMask::POSITIVE_Y;
  if (clipPos.w < -clipPos.y) mask |= FrustumClipMask::NEGATIVE_Y;
  if (clipPos.w < clipPos.z) mask |= FrustumClipMask::POSITIVE_Z;
  if (clipPos.w < -clipPos.z) mask |= FrustumClipMask::NEGATIVE_Z;
  return mask;
}

void RendererSoft::interpolateVertex(VertexHolder &out, VertexHolder &v0, VertexHolder &v1, float t) {
  out.vertexHolder = MemoryUtils::makeBuffer<uint8_t>(vao_->vertexStride);
  out.vertex = out.vertexHolder.get();
  out.varyingsHolder = MemoryUtils::makeAlignedBuffer<float>(varyingsAlignedCnt_);
  out.varyings = out.varyingsHolder.get();

  // interpolate vertex (only support float element right now)
  const float *vertexIn[2] = {(float *) v0.vertex, (float *) v1.vertex};
  interpolateLinear((float *) out.vertex, vertexIn, vao_->vertexStride / sizeof(float), t);

  // vertex shader
  vertexShaderImpl(out);
}

void RendererSoft::interpolateLinear(float *varsOut, const float *varsIn[2], size_t elemCnt, float t) {
  const float *inVar0 = varsIn[0];
  const float *inVar1 = varsIn[1];

  if (inVar0 == nullptr || inVar1 == nullptr) {
    return;
  }

  for (int i = 0; i < elemCnt; i++) {
    varsOut[i] = glm::mix(*(inVar0 + i), *(inVar1 + i), t);
  }
}

void RendererSoft::interpolateBarycentric(float *varsOut,
                                          const float *varsIn[3],
                                          size_t elemCnt,
                                          glm::aligned_vec4 &bc) {
  const float *inVar0 = varsIn[0];
  const float *inVar1 = varsIn[1];
  const float *inVar2 = varsIn[2];

  if (inVar0 == nullptr || inVar1 == nullptr || inVar2 == nullptr) {
    return;
  }

  bool simd_enabled = false;
#if defined(SOFTGL_SIMD_X86) || defined(SOFTGL_SIMD_NEON)
  if ((PTR_ADDR(inVar0) % SOFTGL_ALIGNMENT == 0) &&
      (PTR_ADDR(inVar1) % SOFTGL_ALIGNMENT == 0) &&
      (PTR_ADDR(inVar2) % SOFTGL_ALIGNMENT == 0) &&
      (PTR_ADDR(varsOut) % SOFTGL_ALIGNMENT == 0)) {
    simd_enabled = true;
  }
#endif

  if (simd_enabled) {
    interpolateBarycentricSIMD(varsOut, varsIn, elemCnt, bc);
  } else {
    for (int i = 0; i < elemCnt; i++) {
      varsOut[i] = glm::dot(bc, glm::vec4(*(inVar0 + i), *(inVar1 + i), *(inVar2 + i), 0.f));
    }
  }
}

void RendererSoft::interpolateBarycentricSIMD(float *varsOut,
                                              const float *varsIn[3],
                                              size_t elemCnt,
                                              glm::aligned_vec4 &bc) {
#if defined(SOFTGL_SIMD_X86)
  const float *inVar0 = varsIn[0];
  const float *inVar1 = varsIn[1];
  const float *inVar2 = varsIn[2];

  uint32_t idx = 0;
  uint32_t end;

  end = elemCnt & (~7);
  if (end > 0) {
    __m256 bc0 = _mm256_set1_ps(bc[0]);
    __m256 bc1 = _mm256_set1_ps(bc[1]);
    __m256 bc2 = _mm256_set1_ps(bc[2]);

    for (; idx < end; idx += 8) {
      __m256 sum = _mm256_mul_ps(_mm256_load_ps(inVar0 + idx), bc0);
      sum = _mm256_fmadd_ps(_mm256_load_ps(inVar1 + idx), bc1, sum);
      sum = _mm256_fmadd_ps(_mm256_load_ps(inVar2 + idx), bc2, sum);
      _mm256_store_ps(varsOut + idx, sum);
    }
  }

  end = idx + ((elemCnt - idx) & (~3));
  if (end > idx) {
    __m128 bc0 = _mm_set1_ps(bc[0]);
    __m128 bc1 = _mm_set1_ps(bc[1]);
    __m128 bc2 = _mm_set1_ps(bc[2]);

    for (; idx < end; idx += 4) {
      __m128 sum = _mm_mul_ps(_mm_load_ps(inVar0 + idx), bc0);
      sum = _mm_fmadd_ps(_mm_load_ps(inVar1 + idx), bc1, sum);
      sum = _mm_fmadd_ps(_mm_load_ps(inVar2 + idx), bc2, sum);
      _mm_store_ps(varsOut + idx, sum);
    }
  }

  for (; idx < elemCnt; idx++) {
    varsOut[idx] = 0;
    varsOut[idx] += *(inVar0 + idx) * bc[0];
    varsOut[idx] += *(inVar1 + idx) * bc[1];
    varsOut[idx] += *(inVar2 + idx) * bc[2];
  }
#elif defined(SOFTGL_SIMD_NEON)
  const float *inVar0 = varsIn[0];
  const float *inVar1 = varsIn[1];
  const float *inVar2 = varsIn[2];

  uint32_t idx = 0;
  uint32_t end = elemCnt & (~3);
  if (end > 0) {
    float32x4_t bc0 = vdupq_n_f32(bc[0]);
    float32x4_t bc1 = vdupq_n_f32(bc[1]);
    float32x4_t bc2 = vdupq_n_f32(bc[2]);

    for (; idx < end; idx += 4) {
      float32x4_t sum = vmulq_f32(vld1q_f32(inVar0 + idx), bc0);
      sum = vfmaq_f32(sum, vld1q_f32(inVar1 + idx), bc1);
      sum = vfmaq_f32(sum, vld1q_f32(inVar2 + idx), bc2);
      vst1q_f32(varsOut + idx, sum);
    }
  }

  for (; idx < elemCnt; idx++) {
    varsOut[idx] = 0;
    varsOut[idx] += *(inVar0 + idx) * bc[0];
    varsOut[idx] += *(inVar1 + idx) * bc[1];
    varsOut[idx] += *(inVar2 + idx) * bc[2];
  }
#else
  const float *inVar0 = varsIn[0];
  const float *inVar1 = varsIn[1];
  const float *inVar2 = varsIn[2];

  for (size_t idx = 0; idx < elemCnt; idx++) {
    varsOut[idx] = std::fma(inVar2[idx], bc[2], std::fma(inVar1[idx], bc[1], inVar0[idx] * bc[0]));
  }
#endif
}

}
