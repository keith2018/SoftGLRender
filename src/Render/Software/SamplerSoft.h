/*
 * SoftGLRender
 * @author 	: keith@robot9.me
 *
 */

#pragma once

#include <cstdint>
#include <cmath>
#include "Base/SIMD.h"
#include "TextureSoft.h"

namespace SoftGL {

// ---------------------------------------------------------------------------
// Scalar & 4-wide SIMD coordinate wrapping + addressing helpers
// ---------------------------------------------------------------------------

static inline int wrapCoordScalar(int i, int n, WrapMode wrap, bool &inBounds) {
  switch (wrap) {
    case Wrap_REPEAT: {
      if ((n & (n - 1)) == 0) {
        return i & (n - 1);
      }
      int r = i % n;
      return r < 0 ? r + n : r;
    }
    case Wrap_MIRRORED_REPEAT: {
      int period = 2 * n;
      int r;
      if ((n & (n - 1)) == 0) {
        r = i & (period - 1);
      } else {
        r = i % period;
        if (r < 0) r += period;
      }
      r -= n;
      r = (r >= 0) ? r : (-1 - r);
      return n - 1 - r;
    }
    case Wrap_CLAMP_TO_EDGE:
      return i < 0 ? 0 : (i >= n ? n - 1 : i);
    case Wrap_CLAMP_TO_BORDER:
      if (i < 0 || i >= n) {
        inBounds = false;
        return 0;
      }
      return i;
  }
  return 0;
}

static inline SimdI4 wrapCoord4(SimdI4 c, int n, WrapMode wrap, SimdI4 &inBoundsMask) {
  const SimdI4 zero = SimdI4::splat(0);
  const SimdI4 maxC = SimdI4::splat(n - 1);
  switch (wrap) {
    case Wrap_REPEAT: {
      if ((n & (n - 1)) == 0) {
        return c & maxC;
      }
      SimdF4 fc = SimdF4::fromInt(c);
      SimdI4 q = SimdF4::toInt(SimdF4::floor(fc * SimdF4::splat(1.0f / (float) n)));
      SimdI4 r = c - q * SimdI4::splat(n);
      r = SimdI4::select(SimdI4::lt(r, zero), r + SimdI4::splat(n), r);
      return SimdI4::min(SimdI4::max(r, zero), maxC);
    }
    case Wrap_MIRRORED_REPEAT: {
      int period = 2 * n;
      SimdI4 r;
      if ((n & (n - 1)) == 0) {
        r = c & SimdI4::splat(period - 1);
      } else {
        SimdF4 fc = SimdF4::fromInt(c);
        SimdI4 q = SimdF4::toInt(SimdF4::floor(fc * SimdF4::splat(1.0f / (float) period)));
        r = c - q * SimdI4::splat(period);
        r = SimdI4::select(SimdI4::lt(r, zero), r + SimdI4::splat(period), r);
      }
      r = r - SimdI4::splat(n);
      SimdI4 neg = SimdI4::lt(r, zero);
      r = SimdI4::select(neg, SimdI4::splat(-1) - r, r);
      return SimdI4::min(SimdI4::max(maxC - r, zero), maxC);
    }
    case Wrap_CLAMP_TO_EDGE:
      return SimdI4::min(SimdI4::max(c, zero), maxC);
    case Wrap_CLAMP_TO_BORDER: {
      SimdI4 ok = SimdI4::ge(c, zero) & SimdI4::lt(c, SimdI4::splat(n));
      inBoundsMask = inBoundsMask & ok;
      return SimdI4::min(SimdI4::max(c, zero), maxC);
    }
  }
  return zero;
}

template<typename T>
static inline size_t texelIndexFast(const Buffer<T> *buffer, int x, int y) {
  if (buffer->isLinear()) {
    return (size_t) y * buffer->getInnerWidth() + (size_t) x;
  }
  if (buffer->isTiled()) {
    return Buffer<T>::tiled4x4Index((size_t) x, (size_t) y, buffer->getTileWidth());
  }
  return buffer->convertIndex((size_t) x, (size_t) y);
}

template<typename T>
static inline SimdI4 texelIndex4Fast(const Buffer<T> *buffer, SimdI4 x, SimdI4 y) {
  if (buffer->isLinear()) {
    return y * SimdI4::splat((int32_t) buffer->getInnerWidth()) + x;
  }
  if (buffer->isTiled()) {
    SimdI4 tileW = SimdI4::splat((int32_t) buffer->getTileWidth());
    SimdI4 tileIdx = (y.shr<2>() * tileW + x.shr<2>()).shl<4>();
    SimdI4 inTile = ((y & SimdI4::splat(3)).shl<2>()) | (x & SimdI4::splat(3));
    return tileIdx | inTile;
  }
  alignas(16) int32_t xv[4], yv[4], out[4];
  x.store(xv);
  y.store(yv);
  for (int i = 0; i < 4; i++) {
    out[i] = (int32_t) buffer->convertIndex((size_t) xv[i], (size_t) yv[i]);
  }
  return SimdI4::load(out);
}

// ---------------------------------------------------------------------------
// Precomputed 4-wide bilinear addressing plan for quad & multi-map UV reuse
// ---------------------------------------------------------------------------

struct QuadLevelFetch {
  alignas(16) int32_t off00[4];
  alignas(16) int32_t off10[4];
  alignas(16) int32_t off01[4];
  alignas(16) int32_t off11[4];
  alignas(16) int32_t mask00[4];
  alignas(16) int32_t mask10[4];
  alignas(16) int32_t mask01[4];
  alignas(16) int32_t mask11[4];
  alignas(16) float ux[4];
  alignas(16) float uy[4];
  bool checkBorder = false;
};

struct QuadSample2DPlan {
  size_t width = 0;
  size_t height = 0;
  size_t levelCount = 0;
  WrapMode wrapS = Wrap_CLAMP_TO_EDGE;
  WrapMode wrapT = Wrap_CLAMP_TO_EDGE;
  FilterMode filterMin = Filter_LINEAR;
  FilterMode filterMag = Filter_LINEAR;
  BufferLayout layoutHi = Layout_Linear;
  BufferLayout layoutLo = Layout_Linear;
  int levelHi = 0;
  int levelLo = 0;
  float mipFrac = 0.f;
  bool nearest = false;
  bool trilinear = false;
  bool valid = false;
  QuadLevelFetch hi;
  QuadLevelFetch lo;
};

// ---------------------------------------------------------------------------
// BaseSampler
// ---------------------------------------------------------------------------

template<typename T>
class BaseSampler {
 public:
  virtual ~BaseSampler() = default;
  virtual bool empty() = 0;
  inline size_t width() const { return width_; }
  inline size_t height() const { return height_; }
  inline bool useMipmapsEnabled() const { return useMipmaps; }
  inline WrapMode wrapMode() const { return wrapS_; }
  inline WrapMode wrapS() const { return wrapS_; }
  inline WrapMode wrapT() const { return wrapT_; }
  inline FilterMode filterMode() const { return filterMin_; }
  inline FilterMode filterMag() const { return filterMag_; }
  inline T &borderColor() { return borderColor_; }
  inline const T &borderColor() const { return borderColor_; }

  T textureImpl(TextureImageSoft<T> *tex, glm::vec2 &uv, float lod = 0.f, glm::ivec2 offset = glm::ivec2(0));
  static T sampleNearest(Buffer<T> *buffer, glm::vec2 &uv, WrapMode wrapS, WrapMode wrapT, glm::ivec2 &offset, T border);
  static T sampleBilinear(Buffer<T> *buffer, glm::vec2 &uv, WrapMode wrapS, WrapMode wrapT, glm::ivec2 &offset, T border);

  static T pixelWithWrapMode(Buffer<T> *buffer, int x, int y, WrapMode wrapS, WrapMode wrapT, T border);
  static void sampleBufferBilinear(Buffer<T> *buffer_out, Buffer<T> *buffer_in, T border);
  static T samplePixelBilinear(Buffer<T> *buffer, glm::vec2 uv, WrapMode wrapS, WrapMode wrapT, T border);

  static inline float computeLod2D(const glm::vec2 &uv0, const glm::vec2 &uv1, const glm::vec2 &uv2,
                                   size_t w, size_t h) {
    glm::vec2 texSize((float) w, (float) h);
    glm::vec2 dx = (uv1 - uv0) * texSize;
    glm::vec2 dy = (uv2 - uv0) * texSize;
    float d = std::max(glm::dot(dx, dx), glm::dot(dy, dy));
    return d > 1.0f ? 0.5f * std::log2(d) : 0.0f;
  }

  inline void setWrapMode(WrapMode wrapS, WrapMode wrapT) {
    wrapS_ = wrapS;
    wrapT_ = wrapT;
  }
  inline void setFilterMode(FilterMode filterMin, FilterMode filterMag) {
    filterMin_ = filterMin;
    filterMag_ = filterMag;
  }

  static void generateMipmaps(TextureImageSoft<T> *tex, bool sample);

 protected:
  T borderColor_{};
  size_t width_ = 0;
  size_t height_ = 0;

  bool useMipmaps = false;
  WrapMode wrapS_ = Wrap_CLAMP_TO_EDGE;
  WrapMode wrapT_ = Wrap_CLAMP_TO_EDGE;
  FilterMode filterMin_ = Filter_LINEAR;
  FilterMode filterMag_ = Filter_LINEAR;
};

// ---------------------------------------------------------------------------
// RGBA8 SIMD fast-path sampling directly to normalized glm::vec4
// ---------------------------------------------------------------------------

static inline glm::vec4 sampleNearestRGBA8Float4(const Buffer<RGBA> *buffer, glm::vec2 uv,
                                                 WrapMode wrapS, WrapMode wrapT, glm::ivec2 offset, RGBA border) {
  int w = (int) buffer->getWidth();
  int h = (int) buffer->getHeight();
  int x = (int) std::floor(uv.x * (float) w) + offset.x;
  int y = (int) std::floor(uv.y * (float) h) + offset.y;

  bool inBounds = true;
  if (x < 0 || x >= w || y < 0 || y >= h) {
    x = wrapCoordScalar(x, w, wrapS, inBounds);
    y = wrapCoordScalar(y, h, wrapT, inBounds);
    if (!inBounds) {
      return simdRgba8ToVec4(border);
    }
  }
  const RGBA *data = buffer->getRawDataPtr();
  return simdRgba8ToVec4(data[texelIndexFast(buffer, x, y)]);
}

static inline glm::vec4 sampleBilinearRGBA8Float4(const Buffer<RGBA> *buffer, glm::vec2 uv,
                                                  WrapMode wrapS, WrapMode wrapT, glm::ivec2 offset, RGBA border) {
  int w = (int) buffer->getWidth();
  int h = (int) buffer->getHeight();
  float fx = uv.x * (float) w + (float) offset.x - 0.5f;
  float fy = uv.y * (float) h + (float) offset.y - 0.5f;
  int x = (int) std::floor(fx);
  int y = (int) std::floor(fy);
  float ux = fx - (float) x;
  float uy = fy - (float) y;

  const RGBA *data = buffer->getRawDataPtr();
  if (x >= 0 && x + 1 < w && y >= 0 && y + 1 < h) {
    if (buffer->isLinear()) {
      size_t stride = buffer->getInnerWidth();
      const RGBA *row0 = data + (size_t) y * stride + x;
      return simdBilinearRGBA8Rows(row0, row0 + stride, ux, uy);
    }
    if (buffer->isTiled()) {
      size_t tileW = buffer->getTileWidth();
      if ((x & 3) < 3 && (y & 3) < 3) {
        const RGBA *row0 = data + Buffer<RGBA>::tiled4x4Index((size_t) x, (size_t) y, tileW);
        return simdBilinearRGBA8Rows(row0, row0 + 4, ux, uy);
      }
      return simdBilinearRGBA8(
          data[Buffer<RGBA>::tiled4x4Index((size_t) x, (size_t) y, tileW)],
          data[Buffer<RGBA>::tiled4x4Index((size_t) (x + 1), (size_t) y, tileW)],
          data[Buffer<RGBA>::tiled4x4Index((size_t) x, (size_t) (y + 1), tileW)],
          data[Buffer<RGBA>::tiled4x4Index((size_t) (x + 1), (size_t) (y + 1), tileW)],
          ux, uy);
    }
  }

  if (wrapS == Wrap_REPEAT && wrapT == Wrap_REPEAT &&
      w > 0 && h > 0 && (w & (w - 1)) == 0 && (h & (h - 1)) == 0) {
    int x0 = x & (w - 1);
    int x1 = (x + 1) & (w - 1);
    int y0 = y & (h - 1);
    int y1 = (y + 1) & (h - 1);
    if (buffer->isLinear()) {
      size_t stride = buffer->getInnerWidth();
      const RGBA *row0 = data + (size_t) y0 * stride;
      const RGBA *row1 = data + (size_t) y1 * stride;
      return simdBilinearRGBA8(row0[x0], row0[x1], row1[x0], row1[x1], ux, uy);
    }
    if (buffer->isTiled()) {
      size_t tileW = buffer->getTileWidth();
      return simdBilinearRGBA8(
          data[Buffer<RGBA>::tiled4x4Index((size_t) x0, (size_t) y0, tileW)],
          data[Buffer<RGBA>::tiled4x4Index((size_t) x1, (size_t) y0, tileW)],
          data[Buffer<RGBA>::tiled4x4Index((size_t) x0, (size_t) y1, tileW)],
          data[Buffer<RGBA>::tiled4x4Index((size_t) x1, (size_t) y1, tileW)],
          ux, uy);
    }
  }

  auto fetch = [&](int px, int py) -> RGBA {
    bool ok = true;
    int wx = wrapCoordScalar(px, w, wrapS, ok);
    int wy = wrapCoordScalar(py, h, wrapT, ok);
    return ok ? data[texelIndexFast(buffer, wx, wy)] : border;
  };
  return simdBilinearRGBA8(fetch(x, y), fetch(x + 1, y), fetch(x, y + 1), fetch(x + 1, y + 1), ux, uy);
}

static inline glm::vec4 sampleTextureRGBA8Float4(TextureImageSoft<RGBA> *tex, glm::vec2 uv,
                                                 float lod, glm::ivec2 offset,
                                                 FilterMode filterMin, FilterMode filterMag,
                                                 WrapMode wrapS, WrapMode wrapT, RGBA border) {
  if (tex == nullptr || tex->empty()) {
    return glm::vec4(0.f);
  }
  if (lod <= 0.f) {
    return (filterMag == Filter_NEAREST)
               ? sampleNearestRGBA8Float4(tex->levels[0]->buffer.get(), uv, wrapS, wrapT, offset, border)
               : sampleBilinearRGBA8Float4(tex->levels[0]->buffer.get(), uv, wrapS, wrapT, offset, border);
  }
  if (filterMin == Filter_NEAREST) {
    return sampleNearestRGBA8Float4(tex->levels[0]->buffer.get(), uv, wrapS, wrapT, offset, border);
  }
  if (filterMin == Filter_LINEAR) {
    return sampleBilinearRGBA8Float4(tex->levels[0]->buffer.get(), uv, wrapS, wrapT, offset, border);
  }

  int maxLevel = (int) tex->levels.size() - 1;
  if (filterMin == Filter_NEAREST_MIPMAP_NEAREST || filterMin == Filter_LINEAR_MIPMAP_NEAREST) {
    int level = glm::clamp((int) std::ceil(lod + 0.5f) - 1, 0, maxLevel);
    const Buffer<RGBA> *buf = tex->levels[level]->buffer.get();
    return (filterMin == Filter_NEAREST_MIPMAP_NEAREST)
               ? sampleNearestRGBA8Float4(buf, uv, wrapS, wrapT, offset, border)
               : sampleBilinearRGBA8Float4(buf, uv, wrapS, wrapT, offset, border);
  }

  int levelHi = glm::clamp((int) std::floor(lod), 0, maxLevel);
  int levelLo = glm::clamp(levelHi + 1, 0, maxLevel);
  const Buffer<RGBA> *bufHi = tex->levels[levelHi]->buffer.get();
  bool isNearest = (filterMin == Filter_NEAREST_MIPMAP_LINEAR);
  glm::vec4 hi = isNearest ? sampleNearestRGBA8Float4(bufHi, uv, wrapS, wrapT, offset, border)
                           : sampleBilinearRGBA8Float4(bufHi, uv, wrapS, wrapT, offset, border);
  if (levelHi == levelLo) {
    return hi;
  }
  const Buffer<RGBA> *bufLo = tex->levels[levelLo]->buffer.get();
  glm::vec4 lo = isNearest ? sampleNearestRGBA8Float4(bufLo, uv, wrapS, wrapT, offset, border)
                           : sampleBilinearRGBA8Float4(bufLo, uv, wrapS, wrapT, offset, border);
  return simdLerpVec4(hi, lo, lod - std::floor(lod));
}

// ---------------------------------------------------------------------------
// 4-wide Quad SIMD sampling helpers (addressing plan + execution)
// ---------------------------------------------------------------------------

static inline void computeQuadLevelFetch(QuadLevelFetch &lvl, const Buffer<RGBA> *buffer,
                                         SimdF4 u4, SimdF4 v4, WrapMode wrapS, WrapMode wrapT, bool nearest) {
  int w = (int) buffer->getWidth();
  int h = (int) buffer->getHeight();
  SimdF4 fw = SimdF4::splat((float) w);
  SimdF4 fh = SimdF4::splat((float) h);

  lvl.checkBorder = (wrapS == Wrap_CLAMP_TO_BORDER || wrapT == Wrap_CLAMP_TO_BORDER);
  if (nearest) {
    SimdI4 x = SimdF4::toInt(SimdF4::floor(u4 * fw));
    SimdI4 y = SimdF4::toInt(SimdF4::floor(v4 * fh));
    SimdI4 m = SimdI4::splat(-1);
    SimdI4 wx = wrapCoord4(x, w, wrapS, m);
    SimdI4 wy = wrapCoord4(y, h, wrapT, m);
    texelIndex4Fast(buffer, wx, wy).store(lvl.off00);
    if (lvl.checkBorder) {
      m.store(lvl.mask00);
    }
    return;
  }

  SimdF4 fx = SimdF4::fma(u4, fw, SimdF4::splat(-0.5f));
  SimdF4 fy = SimdF4::fma(v4, fh, SimdF4::splat(-0.5f));
  SimdF4 flx = SimdF4::floor(fx);
  SimdF4 fly = SimdF4::floor(fy);
  (fx - flx).store(lvl.ux);
  (fy - fly).store(lvl.uy);

  SimdI4 x0 = SimdF4::toInt(flx);
  SimdI4 y0 = SimdF4::toInt(fly);
  SimdI4 x1 = x0 + SimdI4::splat(1);
  SimdI4 y1 = y0 + SimdI4::splat(1);

  SimdI4 mx0 = SimdI4::splat(-1), mx1 = SimdI4::splat(-1);
  SimdI4 my0 = SimdI4::splat(-1), my1 = SimdI4::splat(-1);
  SimdI4 wx0 = wrapCoord4(x0, w, wrapS, mx0);
  SimdI4 wx1 = wrapCoord4(x1, w, wrapS, mx1);
  SimdI4 wy0 = wrapCoord4(y0, h, wrapT, my0);
  SimdI4 wy1 = wrapCoord4(y1, h, wrapT, my1);

  texelIndex4Fast(buffer, wx0, wy0).store(lvl.off00);
  texelIndex4Fast(buffer, wx1, wy0).store(lvl.off10);
  texelIndex4Fast(buffer, wx0, wy1).store(lvl.off01);
  texelIndex4Fast(buffer, wx1, wy1).store(lvl.off11);

  if (lvl.checkBorder) {
    (mx0 & my0).store(lvl.mask00);
    (mx1 & my0).store(lvl.mask10);
    (mx0 & my1).store(lvl.mask01);
    (mx1 & my1).store(lvl.mask11);
  }
}

static inline void evalQuadLevelRGBA8(const QuadLevelFetch &lvl, const Buffer<RGBA> *buffer,
                                      RGBA border, bool nearest, uint8_t activeMask, glm::vec4 out[4]) {
  const RGBA *data = buffer->getRawDataPtr();
  if (nearest) {
    for (int i = 0; i < 4; i++) {
      if (!(activeMask & (1u << i))) continue;
      RGBA c = (!lvl.checkBorder || lvl.mask00[i]) ? data[lvl.off00[i]] : border;
      out[i] = simdRgba8ToVec4(c);
    }
    return;
  }

  if (!lvl.checkBorder) {
    for (int i = 0; i < 4; i++) {
      if (!(activeMask & (1u << i))) continue;
      out[i] = simdBilinearRGBA8(data[lvl.off00[i]], data[lvl.off10[i]],
                                 data[lvl.off01[i]], data[lvl.off11[i]],
                                 lvl.ux[i], lvl.uy[i]);
    }
  } else {
    for (int i = 0; i < 4; i++) {
      if (!(activeMask & (1u << i))) continue;
      RGBA c00 = lvl.mask00[i] ? data[lvl.off00[i]] : border;
      RGBA c10 = lvl.mask10[i] ? data[lvl.off10[i]] : border;
      RGBA c01 = lvl.mask01[i] ? data[lvl.off01[i]] : border;
      RGBA c11 = lvl.mask11[i] ? data[lvl.off11[i]] : border;
      out[i] = simdBilinearRGBA8(c00, c10, c01, c11, lvl.ux[i], lvl.uy[i]);
    }
  }
}

// ---------------------------------------------------------------------------
// BaseSampler2D
// ---------------------------------------------------------------------------

template<typename T>
class BaseSampler2D : public BaseSampler<T> {
 public:
  inline void setImage(TextureImageSoft<T> *tex) {
    tex_ = tex;
    BaseSampler<T>::width_ = (tex_ == nullptr) ? 0 : tex_->getWidth();
    BaseSampler<T>::height_ = (tex_ == nullptr) ? 0 : tex_->getHeight();
    BaseSampler<T>::useMipmaps = BaseSampler<T>::filterMin_ > Filter_LINEAR;
  }

  inline TextureImageSoft<T> *getImage() const { return tex_; }

  inline bool empty() override { return tex_ == nullptr; }

  T texture2DImpl(glm::vec2 &uv, float bias = 0.f) {
    return texture2DLodImpl(uv, bias);
  }

  T texture2DLodImpl(glm::vec2 &uv, float lod = 0.f, glm::ivec2 offset = glm::ivec2(0)) {
    return BaseSampler<T>::textureImpl(tex_, uv, lod, offset);
  }

 private:
  TextureImageSoft<T> *tex_ = nullptr;
};

// ---------------------------------------------------------------------------
// Mipmap generation (SIMD 2x2 fast path for linear RGBA8)
// ---------------------------------------------------------------------------

template<typename T>
void BaseSampler<T>::generateMipmaps(TextureImageSoft<T> *tex, bool sample) {
  int width = tex->getWidth();
  int height = tex->getHeight();

  auto level0 = tex->getBuffer();
  tex->levels.resize(1);
  tex->levels[0] = level0;

  uint32_t levelCount = static_cast<uint32_t>(std::floor(std::log2(std::max(width, height)))) + 1;
  for (uint32_t level = 1; level < levelCount; level++) {
    tex->levels.push_back(std::make_shared<ImageBufferSoft<T>>(std::max(1, width >> level), std::max(1, height >> level)));
  }

  if (!sample) {
    return;
  }

  for (size_t i = 1; i < tex->levels.size(); i++) {
    BaseSampler<T>::sampleBufferBilinear(tex->levels[i]->buffer.get(), tex->levels[i - 1]->buffer.get(), T(0));
  }
}

template<typename T>
void TextureImageSoft<T>::generateMipmap(bool sample) {
  BaseSampler<T>::generateMipmaps(this, sample);
}

template<typename T>
T BaseSampler<T>::textureImpl(TextureImageSoft<T> *tex, glm::vec2 &uv, float lod, glm::ivec2 offset) {
  if (tex != nullptr && !tex->empty()) {
    if (lod <= 0.f) {
      return (filterMag_ == Filter_NEAREST)
                 ? sampleNearest(tex->levels[0]->buffer.get(), uv, wrapS_, wrapT_, offset, borderColor_)
                 : sampleBilinear(tex->levels[0]->buffer.get(), uv, wrapS_, wrapT_, offset, borderColor_);
    }
    if (filterMin_ == Filter_NEAREST) {
      return sampleNearest(tex->levels[0]->buffer.get(), uv, wrapS_, wrapT_, offset, borderColor_);
    }
    if (filterMin_ == Filter_LINEAR) {
      return sampleBilinear(tex->levels[0]->buffer.get(), uv, wrapS_, wrapT_, offset, borderColor_);
    }

    int max_level = (int) tex->levels.size() - 1;
    if (filterMin_ == Filter_NEAREST_MIPMAP_NEAREST || filterMin_ == Filter_LINEAR_MIPMAP_NEAREST) {
      int level = glm::clamp((int) std::ceil(lod + 0.5f) - 1, 0, max_level);
      if (filterMin_ == Filter_NEAREST_MIPMAP_NEAREST) {
        return sampleNearest(tex->levels[level]->buffer.get(), uv, wrapS_, wrapT_, offset, borderColor_);
      }
      return sampleBilinear(tex->levels[level]->buffer.get(), uv, wrapS_, wrapT_, offset, borderColor_);
    }

    if (filterMin_ == Filter_NEAREST_MIPMAP_LINEAR || filterMin_ == Filter_LINEAR_MIPMAP_LINEAR) {
      int level_hi = glm::clamp((int) std::floor(lod), 0, max_level);
      int level_lo = glm::clamp(level_hi + 1, 0, max_level);

      T texel_hi = (filterMin_ == Filter_NEAREST_MIPMAP_LINEAR)
                       ? sampleNearest(tex->levels[level_hi]->buffer.get(), uv, wrapS_, wrapT_, offset, borderColor_)
                       : sampleBilinear(tex->levels[level_hi]->buffer.get(), uv, wrapS_, wrapT_, offset, borderColor_);
      if (level_hi == level_lo) {
        return texel_hi;
      }
      T texel_lo = (filterMin_ == Filter_NEAREST_MIPMAP_LINEAR)
                       ? sampleNearest(tex->levels[level_lo]->buffer.get(), uv, wrapS_, wrapT_, offset, borderColor_)
                       : sampleBilinear(tex->levels[level_lo]->buffer.get(), uv, wrapS_, wrapT_, offset, borderColor_);
      return glm::mix(texel_hi, texel_lo, lod - std::floor(lod));
    }
  }
  return T(0);
}

template<typename T>
T BaseSampler<T>::pixelWithWrapMode(Buffer<T> *buffer, int x, int y, WrapMode wrapS, WrapMode wrapT, T border) {
  int w = (int) buffer->getWidth();
  int h = (int) buffer->getHeight();
  bool inBounds = true;
  x = wrapCoordScalar(x, w, wrapS, inBounds);
  y = wrapCoordScalar(y, h, wrapT, inBounds);
  if (!inBounds) {
    return border;
  }
  return buffer->getRawDataPtr()[texelIndexFast(buffer, x, y)];
}

template<typename T>
T BaseSampler<T>::sampleNearest(Buffer<T> *buffer, glm::vec2 &uv, WrapMode wrapS, WrapMode wrapT, glm::ivec2 &offset, T border) {
  int w = (int) buffer->getWidth();
  int h = (int) buffer->getHeight();
  int x = (int) std::floor(uv.x * (float) w) + offset.x;
  int y = (int) std::floor(uv.y * (float) h) + offset.y;

  if (x >= 0 && x < w && y >= 0 && y < h) {
    return buffer->getRawDataPtr()[texelIndexFast(buffer, x, y)];
  }
  return pixelWithWrapMode(buffer, x, y, wrapS, wrapT, border);
}

template<typename T>
T BaseSampler<T>::sampleBilinear(Buffer<T> *buffer, glm::vec2 &uv, WrapMode wrapS, WrapMode wrapT, glm::ivec2 &offset, T border) {
  glm::vec2 texUV = uv * glm::vec2(buffer->getWidth(), buffer->getHeight());
  texUV.x += (float) offset.x;
  texUV.y += (float) offset.y;
  return samplePixelBilinear(buffer, texUV, wrapS, wrapT, border);
}

template<typename T>
void BaseSampler<T>::sampleBufferBilinear(Buffer<T> *buffer_out, Buffer<T> *buffer_in, T border) {
  float ratio_x = (float) buffer_in->getWidth() / (float) buffer_out->getWidth();
  float ratio_y = (float) buffer_in->getHeight() / (float) buffer_out->getHeight();
  glm::vec2 delta = 0.5f * glm::vec2(ratio_x, ratio_y);
  for (int y = 0; y < (int) buffer_out->getHeight(); y++) {
    for (int x = 0; x < (int) buffer_out->getWidth(); x++) {
      glm::vec2 uv = glm::vec2((float) x * ratio_x, (float) y * ratio_y) + delta;
      auto color = samplePixelBilinear(buffer_in, uv, Wrap_CLAMP_TO_EDGE, Wrap_CLAMP_TO_EDGE, border);
      buffer_out->set(x, y, color);
    }
  }
}

template<>
inline void BaseSampler<RGBA>::sampleBufferBilinear(Buffer<RGBA> *buffer_out, Buffer<RGBA> *buffer_in, RGBA border) {
  int inW = (int) buffer_in->getWidth();
  int inH = (int) buffer_in->getHeight();
  int outW = (int) buffer_out->getWidth();
  int outH = (int) buffer_out->getHeight();

  if (buffer_in->isLinear() && buffer_out->isLinear() && inW == outW * 2 && inH == outH * 2) {
    const RGBA *src = buffer_in->getRawDataPtr();
    RGBA *dst = buffer_out->getRawDataPtr();
    size_t inStride = buffer_in->getInnerWidth();
    size_t outStride = buffer_out->getInnerWidth();
    for (int y = 0; y < outH; y++) {
      const RGBA *row0 = src + (size_t) (y * 2) * inStride;
      const RGBA *row1 = row0 + inStride;
      simdDownsampleRow2x2RGBA8(dst + (size_t) y * outStride, row0, row1, outW);
    }
    return;
  }

  float ratio_x = (float) inW / (float) outW;
  float ratio_y = (float) inH / (float) outH;
  glm::vec2 delta = 0.5f * glm::vec2(ratio_x, ratio_y);
  for (int y = 0; y < outH; y++) {
    for (int x = 0; x < outW; x++) {
      glm::vec2 uv = glm::vec2((float) x * ratio_x, (float) y * ratio_y) + delta;
      auto color = samplePixelBilinear(buffer_in, uv, Wrap_CLAMP_TO_EDGE, Wrap_CLAMP_TO_EDGE, border);
      buffer_out->set(x, y, color);
    }
  }
}

template<typename T>
T BaseSampler<T>::samplePixelBilinear(Buffer<T> *buffer, glm::vec2 uv, WrapMode wrapS, WrapMode wrapT, T border) {
  float fx = uv.x - 0.5f;
  float fy = uv.y - 0.5f;
  int x = (int) std::floor(fx);
  int y = (int) std::floor(fy);
  float ux = fx - (float) x;
  float uy = fy - (float) y;

  int w = (int) buffer->getWidth();
  int h = (int) buffer->getHeight();
  T s1, s2, s3, s4;
  if (buffer->isLinear() && x >= 0 && x + 1 < w && y >= 0 && y + 1 < h) {
    const T *data = buffer->getRawDataPtr();
    size_t stride = buffer->getInnerWidth();
    const T *row0 = data + (size_t) y * stride + x;
    const T *row1 = row0 + stride;
    s1 = row0[0];
    s2 = row0[1];
    s3 = row1[0];
    s4 = row1[1];
  } else {
    s1 = pixelWithWrapMode(buffer, x, y, wrapS, wrapT, border);
    s2 = pixelWithWrapMode(buffer, x + 1, y, wrapS, wrapT, border);
    s3 = pixelWithWrapMode(buffer, x, y + 1, wrapS, wrapT, border);
    s4 = pixelWithWrapMode(buffer, x + 1, y + 1, wrapS, wrapT, border);
  }
  return glm::mix(glm::mix(s1, s2, ux), glm::mix(s3, s4, ux), uy);
}

// ---------------------------------------------------------------------------
// BaseSamplerCube (branchless face projection + 4-wide batch sampling)
// ---------------------------------------------------------------------------

template<typename T>
class BaseSamplerCube : public BaseSampler<T> {
 public:
  BaseSamplerCube() {
    BaseSampler<T>::wrapS_ = Wrap_CLAMP_TO_EDGE;
    BaseSampler<T>::wrapT_ = Wrap_CLAMP_TO_EDGE;
    BaseSampler<T>::filterMin_ = Filter_LINEAR;
    BaseSampler<T>::filterMag_ = Filter_LINEAR;
  }

  inline void setImage(TextureImageSoft<T> *tex, int idx) {
    texes_[idx] = tex;
    if (idx == 0) {
      BaseSampler<T>::width_ = (tex == nullptr) ? 0 : tex->getWidth();
      BaseSampler<T>::height_ = (tex == nullptr) ? 0 : tex->getHeight();
      BaseSampler<T>::useMipmaps = BaseSampler<T>::filterMin_ > Filter_LINEAR;
    }
  }

  inline TextureImageSoft<T> *getImage(int idx) const { return texes_[idx]; }

  inline bool empty() override { return texes_[0] == nullptr; }

  T textureCubeImpl(glm::vec3 &coord, float bias = 0.f) {
    return textureCubeLodImpl(coord, bias);
  }

  T textureCubeLodImpl(glm::vec3 &coord, float lod = 0.f) {
    int index;
    glm::vec2 uv;
    convertXYZ2UV(coord.x, coord.y, coord.z, &index, &uv.x, &uv.y);
    return BaseSampler<T>::textureImpl(texes_[index], uv, lod);
  }

  static inline void convertXYZ2UV(float x, float y, float z, int *index, float *u, float *v) {
    float absX = std::fabs(x);
    float absY = std::fabs(y);
    float absZ = std::fabs(z);
    float maxAxis, uc, vc;

    if (absX >= absY && absX >= absZ) {
      maxAxis = absX;
      if (x > 0.f) {
        uc = -z; vc = y; *index = 0;
      } else {
        uc = z;  vc = y; *index = 1;
      }
    } else if (absY >= absZ) {
      maxAxis = absY;
      if (y > 0.f) {
        uc = x; vc = -z; *index = 2;
      } else {
        uc = x; vc = z;  *index = 3;
      }
    } else {
      maxAxis = absZ;
      if (z > 0.f) {
        uc = x;  vc = y; *index = 4;
      } else {
        uc = -x; vc = y; *index = 5;
      }
    }

    float inv = 0.5f / maxAxis;
    *u = uc * inv + 0.5f;
    *v = -vc * inv + 0.5f;
  }

  // Branchless 4-wide SIMD cube face selection and UV projection.
  static inline void convertXYZ2UV4(SimdF4 x, SimdF4 y, SimdF4 z,
                                    int32_t faceOut[4], SimdF4 &uOut, SimdF4 &vOut) {
    SimdF4 ax = SimdF4::abs(x);
    SimdF4 ay = SimdF4::abs(y);
    SimdF4 az = SimdF4::abs(z);
    SimdF4 zero = SimdF4::splat(0.f);

    SimdI4 xDom = SimdF4::ge(ax, ay) & SimdF4::ge(ax, az);
    SimdI4 notXDom = xDom ^ SimdI4::splat(-1);
    SimdI4 yDom = notXDom & SimdF4::ge(ay, az);

    SimdI4 posX = SimdF4::gt(x, zero);
    SimdI4 posY = SimdF4::gt(y, zero);
    SimdI4 posZ = SimdF4::gt(z, zero);

    // Z-dominant defaults (+Z: face 4, uc=x, vc=y; -Z: face 5, uc=-x, vc=y)
    SimdF4 maxAxis = az;
    SimdF4 uc = SimdF4::select(posZ, x, -x);
    SimdF4 vc = y;
    SimdI4 face = SimdI4::select(posZ, SimdI4::splat(4), SimdI4::splat(5));

    // Y-dominant (+Y: face 2, uc=x, vc=-z; -Y: face 3, uc=x, vc=z)
    maxAxis = SimdF4::select(yDom, ay, maxAxis);
    uc = SimdF4::select(yDom, x, uc);
    vc = SimdF4::select(yDom, SimdF4::select(posY, -z, z), vc);
    face = SimdI4::select(yDom, SimdI4::select(posY, SimdI4::splat(2), SimdI4::splat(3)), face);

    // X-dominant (+X: face 0, uc=-z, vc=y; -X: face 1, uc=z, vc=y)
    maxAxis = SimdF4::select(xDom, ax, maxAxis);
    uc = SimdF4::select(xDom, SimdF4::select(posX, -z, z), uc);
    vc = SimdF4::select(xDom, y, vc);
    face = SimdI4::select(xDom, SimdI4::select(posX, SimdI4::splat(0), SimdI4::splat(1)), face);

    SimdF4 half = SimdF4::splat(0.5f);
    SimdF4 inv = half / maxAxis;
    uOut = SimdF4::fma(uc, inv, half);
    vOut = SimdF4::fma(-vc, inv, half);
    face.store(faceOut);
  }

 private:
  TextureImageSoft<T> *texes_[6] = {nullptr, nullptr, nullptr, nullptr, nullptr, nullptr};
};

// ---------------------------------------------------------------------------
// SamplerSoft wrappers
// ---------------------------------------------------------------------------

class SamplerSoft {
 public:
  virtual ~SamplerSoft() = default;
  virtual TextureType texType() = 0;
  virtual void setTexture(const std::shared_ptr<Texture> &tex) = 0;
};

template<typename T>
class Sampler2DSoft : public SamplerSoft {
 public:
  TextureType texType() override { return TextureType_2D; }

  void setTexture(const std::shared_ptr<Texture> &tex) override {
    tex_ = dynamic_cast<TextureSoft<T> *>(tex.get());
    if (!tex_) {
      return;
    }
    const auto &desc = tex_->getSamplerDesc();
    tex_->getBorderColor(sampler_.borderColor());
    sampler_.setFilterMode(desc.filterMin, desc.filterMag);
    sampler_.setWrapMode(desc.wrapS, desc.wrapT);
    sampler_.setImage(&tex_->getImage());
  }

  inline TextureSoft<T> *getTexture() const { return tex_; }
  inline size_t width() const { return sampler_.width(); }
  inline size_t height() const { return sampler_.height(); }
  inline bool useMipmaps() const { return sampler_.useMipmapsEnabled(); }
  inline WrapMode wrapMode() const { return sampler_.wrapS(); }
  inline FilterMode filterMode() const { return sampler_.filterMode(); }
  inline TextureImageSoft<T> *getImage() const { return sampler_.getImage(); }
  inline const T &borderColor() const { return sampler_.borderColor(); }

  inline T texture2D(glm::vec2 coord, float bias = 0.f) { return sampler_.texture2DImpl(coord, bias); }
  inline T texture2DLod(glm::vec2 coord, float lod = 0.f) { return sampler_.texture2DLodImpl(coord, lod); }
  inline T texture2DLodOffset(glm::vec2 coord, float lod, glm::ivec2 offset) {
    return sampler_.texture2DLodImpl(coord, lod, offset);
  }

  inline glm::vec4 texture2DLodFloat4(glm::vec2 coord, float lod = 0.f, glm::ivec2 offset = glm::ivec2(0)) const;

  // Build or reuse a 4-wide quad addressing plan; enables sharing addressing across PBR maps.
  inline bool planMatches(const QuadSample2DPlan &plan) const;
  inline void prepareQuadPlan(QuadSample2DPlan &plan, SimdF4 u4, SimdF4 v4, float lod) const;
  inline void sampleQuadWithPlan(const QuadSample2DPlan &plan, uint8_t activeMask, glm::vec4 out[4]) const;
  inline void texture2DQuadFloat4(SimdF4 u4, SimdF4 v4, float lod, uint8_t activeMask, glm::vec4 out[4]) const;

 private:
  BaseSampler2D<T> sampler_;
  TextureSoft<T> *tex_ = nullptr;
};

template<>
inline glm::vec4 Sampler2DSoft<RGBA>::texture2DLodFloat4(glm::vec2 coord, float lod, glm::ivec2 offset) const {
  return sampleTextureRGBA8Float4(sampler_.getImage(), coord, lod, offset,
                                  sampler_.filterMode(), sampler_.filterMag(),
                                  sampler_.wrapS(), sampler_.wrapT(), sampler_.borderColor());
}

template<>
inline bool Sampler2DSoft<RGBA>::planMatches(const QuadSample2DPlan &plan) const {
  TextureImageSoft<RGBA> *img = sampler_.getImage();
  if (!plan.valid || img == nullptr || img->empty()) {
    return false;
  }
  if (plan.width != sampler_.width() || plan.height != sampler_.height() ||
      plan.levelCount != img->levels.size() ||
      plan.wrapS != sampler_.wrapS() || plan.wrapT != sampler_.wrapT() ||
      plan.filterMin != sampler_.filterMode() || plan.filterMag != sampler_.filterMag()) {
    return false;
  }
  if (img->levels[plan.levelHi]->buffer->getLayout() != plan.layoutHi) {
    return false;
  }
  if (plan.trilinear && img->levels[plan.levelLo]->buffer->getLayout() != plan.layoutLo) {
    return false;
  }
  return true;
}

template<>
inline void Sampler2DSoft<RGBA>::prepareQuadPlan(QuadSample2DPlan &plan, SimdF4 u4, SimdF4 v4, float lod) const {
  TextureImageSoft<RGBA> *img = sampler_.getImage();
  if (img == nullptr || img->empty()) {
    plan.valid = false;
    return;
  }

  FilterMode fMin = sampler_.filterMode();
  FilterMode fMag = sampler_.filterMag();
  WrapMode wS = sampler_.wrapS();
  WrapMode wT = sampler_.wrapT();
  int maxLevel = (int) img->levels.size() - 1;

  plan.width = sampler_.width();
  plan.height = sampler_.height();
  plan.levelCount = img->levels.size();
  plan.wrapS = wS;
  plan.wrapT = wT;
  plan.filterMin = fMin;
  plan.filterMag = fMag;
  plan.trilinear = false;
  plan.mipFrac = 0.f;

  if (lod <= 0.f) {
    plan.nearest = (fMag == Filter_NEAREST);
    plan.levelHi = 0;
    plan.levelLo = 0;
  } else {
    plan.nearest = (fMin == Filter_NEAREST || fMin == Filter_NEAREST_MIPMAP_NEAREST || fMin == Filter_NEAREST_MIPMAP_LINEAR);
    if (fMin == Filter_NEAREST || fMin == Filter_LINEAR) {
      plan.levelHi = 0;
      plan.levelLo = 0;
    } else if (fMin == Filter_NEAREST_MIPMAP_NEAREST || fMin == Filter_LINEAR_MIPMAP_NEAREST) {
      plan.levelHi = glm::clamp((int) std::ceil(lod + 0.5f) - 1, 0, maxLevel);
      plan.levelLo = plan.levelHi;
    } else {
      plan.levelHi = glm::clamp((int) std::floor(lod), 0, maxLevel);
      plan.levelLo = glm::clamp(plan.levelHi + 1, 0, maxLevel);
      if (plan.levelHi != plan.levelLo) {
        plan.trilinear = true;
        plan.mipFrac = lod - std::floor(lod);
      }
    }
  }

  const Buffer<RGBA> *bufHi = img->levels[plan.levelHi]->buffer.get();
  plan.layoutHi = bufHi->getLayout();
  computeQuadLevelFetch(plan.hi, bufHi, u4, v4, wS, wT, plan.nearest);

  if (plan.trilinear) {
    const Buffer<RGBA> *bufLo = img->levels[plan.levelLo]->buffer.get();
    plan.layoutLo = bufLo->getLayout();
    computeQuadLevelFetch(plan.lo, bufLo, u4, v4, wS, wT, plan.nearest);
  } else {
    plan.layoutLo = plan.layoutHi;
  }
  plan.valid = true;
}

template<>
inline void Sampler2DSoft<RGBA>::sampleQuadWithPlan(const QuadSample2DPlan &plan, uint8_t activeMask, glm::vec4 out[4]) const {
  TextureImageSoft<RGBA> *img = sampler_.getImage();
  if (!plan.valid || img == nullptr || img->empty()) {
    for (int i = 0; i < 4; i++) out[i] = glm::vec4(0.f);
    return;
  }

  const Buffer<RGBA> *bufHi = img->levels[plan.levelHi]->buffer.get();
  evalQuadLevelRGBA8(plan.hi, bufHi, sampler_.borderColor(), plan.nearest, activeMask, out);

  if (plan.trilinear) {
    glm::vec4 loOut[4];
    const Buffer<RGBA> *bufLo = img->levels[plan.levelLo]->buffer.get();
    evalQuadLevelRGBA8(plan.lo, bufLo, sampler_.borderColor(), plan.nearest, activeMask, loOut);
    for (int i = 0; i < 4; i++) {
      if (activeMask & (1u << i)) {
        out[i] = simdLerpVec4(out[i], loOut[i], plan.mipFrac);
      }
    }
  }
}

template<>
inline void Sampler2DSoft<RGBA>::texture2DQuadFloat4(SimdF4 u4, SimdF4 v4, float lod, uint8_t activeMask, glm::vec4 out[4]) const {
  QuadSample2DPlan plan;
  prepareQuadPlan(plan, u4, v4, lod);
  sampleQuadWithPlan(plan, activeMask, out);
}

template<typename T>
class SamplerCubeSoft : public SamplerSoft {
 public:
  TextureType texType() override { return TextureType_CUBE; }

  void setTexture(const std::shared_ptr<Texture> &tex) override {
    tex_ = dynamic_cast<TextureSoft<T> *>(tex.get());
    if (!tex_) {
      return;
    }
    const auto &desc = tex_->getSamplerDesc();
    tex_->getBorderColor(sampler_.borderColor());
    sampler_.setFilterMode(desc.filterMin, desc.filterMag);
    sampler_.setWrapMode(desc.wrapS, desc.wrapT);
    for (int i = 0; i < 6; i++) {
      sampler_.setImage(&tex_->getImage((CubeMapFace) i), i);
    }
  }

  inline TextureSoft<T> *getTexture() const { return tex_; }

  inline T textureCube(glm::vec3 coord, float bias = 0.f) { return sampler_.textureCubeImpl(coord, bias); }
  inline T textureCubeLod(glm::vec3 coord, float lod = 0.f) { return sampler_.textureCubeLodImpl(coord, lod); }

  inline glm::vec4 textureCubeFloat4(glm::vec3 coord, float bias = 0.f) const;
  inline glm::vec4 textureCubeLodFloat4(glm::vec3 coord, float lod = 0.f) const;
  inline void textureCube4Float4(const glm::vec3 dirs[4], uint8_t activeMask, glm::vec4 out[4]) const;
  inline void textureCubeLod4Float4(const glm::vec3 dirs[4], const float lods[4], uint8_t activeMask, glm::vec4 out[4]) const;

 private:
  BaseSamplerCube<T> sampler_;
  TextureSoft<T> *tex_ = nullptr;
};

template<>
inline glm::vec4 SamplerCubeSoft<RGBA>::textureCubeLodFloat4(glm::vec3 coord, float lod) const {
  int face;
  glm::vec2 uv;
  BaseSamplerCube<RGBA>::convertXYZ2UV(coord.x, coord.y, coord.z, &face, &uv.x, &uv.y);
  return sampleTextureRGBA8Float4(sampler_.getImage(face), uv, lod, glm::ivec2(0),
                                  sampler_.filterMode(), sampler_.filterMag(),
                                  sampler_.wrapS(), sampler_.wrapT(), sampler_.borderColor());
}

template<>
inline glm::vec4 SamplerCubeSoft<RGBA>::textureCubeFloat4(glm::vec3 coord, float bias) const {
  return textureCubeLodFloat4(coord, bias);
}

template<>
inline void SamplerCubeSoft<RGBA>::textureCubeLod4Float4(const glm::vec3 dirs[4], const float lods[4],
                                                         uint8_t activeMask, glm::vec4 out[4]) const {
  SimdF4 x = SimdF4::set(dirs[0].x, dirs[1].x, dirs[2].x, dirs[3].x);
  SimdF4 y = SimdF4::set(dirs[0].y, dirs[1].y, dirs[2].y, dirs[3].y);
  SimdF4 z = SimdF4::set(dirs[0].z, dirs[1].z, dirs[2].z, dirs[3].z);

  alignas(16) int32_t faces[4];
  SimdF4 u4, v4;
  BaseSamplerCube<RGBA>::convertXYZ2UV4(x, y, z, faces, u4, v4);

  // Fast uniform-face + uniform-lod path: use 4-wide SIMD addressing directly.
  if (activeMask == 0xFu &&
      faces[0] == faces[1] && faces[0] == faces[2] && faces[0] == faces[3] &&
      lods[0] == lods[1] && lods[0] == lods[2] && lods[0] == lods[3]) {
    TextureImageSoft<RGBA> *img = sampler_.getImage(faces[0]);
    if (img != nullptr && !img->empty()) {
      FilterMode fMin = sampler_.filterMode();
      FilterMode fMag = sampler_.filterMag();
      WrapMode wS = sampler_.wrapS();
      WrapMode wT = sampler_.wrapT();
      bool nearest = (lods[0] <= 0.f)
                         ? (fMag == Filter_NEAREST)
                         : (fMin == Filter_NEAREST || fMin == Filter_NEAREST_MIPMAP_NEAREST || fMin == Filter_NEAREST_MIPMAP_LINEAR);
      int maxLevel = (int) img->levels.size() - 1;
      int levelHi = 0, levelLo = 0;
      float frac = 0.f;
      if (lods[0] > 0.f) {
        if (fMin == Filter_NEAREST_MIPMAP_NEAREST || fMin == Filter_LINEAR_MIPMAP_NEAREST) {
          levelHi = levelLo = glm::clamp((int) std::ceil(lods[0] + 0.5f) - 1, 0, maxLevel);
        } else if (fMin == Filter_NEAREST_MIPMAP_LINEAR || fMin == Filter_LINEAR_MIPMAP_LINEAR) {
          levelHi = glm::clamp((int) std::floor(lods[0]), 0, maxLevel);
          levelLo = glm::clamp(levelHi + 1, 0, maxLevel);
          frac = lods[0] - std::floor(lods[0]);
        }
      }
      QuadLevelFetch qHi;
      const Buffer<RGBA> *bufHi = img->levels[levelHi]->buffer.get();
      computeQuadLevelFetch(qHi, bufHi, u4, v4, wS, wT, nearest);
      evalQuadLevelRGBA8(qHi, bufHi, sampler_.borderColor(), nearest, activeMask, out);
      if (levelHi != levelLo) {
        QuadLevelFetch qLo;
        glm::vec4 loOut[4];
        const Buffer<RGBA> *bufLo = img->levels[levelLo]->buffer.get();
        computeQuadLevelFetch(qLo, bufLo, u4, v4, wS, wT, nearest);
        evalQuadLevelRGBA8(qLo, bufLo, sampler_.borderColor(), nearest, activeMask, loOut);
        for (int i = 0; i < 4; i++) {
          out[i] = simdLerpVec4(out[i], loOut[i], frac);
        }
      }
      return;
    }
  }

  alignas(16) float uArr[4], vArr[4];
  u4.store(uArr);
  v4.store(vArr);
  FilterMode fMin = sampler_.filterMode();
  FilterMode fMag = sampler_.filterMag();
  WrapMode wS = sampler_.wrapS();
  WrapMode wT = sampler_.wrapT();
  RGBA border = sampler_.borderColor();
  for (int i = 0; i < 4; i++) {
    if (!(activeMask & (1u << i))) continue;
    out[i] = sampleTextureRGBA8Float4(sampler_.getImage(faces[i]), glm::vec2(uArr[i], vArr[i]),
                                      lods[i], glm::ivec2(0), fMin, fMag, wS, wT, border);
  }
}

template<>
inline void SamplerCubeSoft<RGBA>::textureCube4Float4(const glm::vec3 dirs[4], uint8_t activeMask, glm::vec4 out[4]) const {
  static const float kZeroLods[4] = {0.f, 0.f, 0.f, 0.f};
  textureCubeLod4Float4(dirs, kZeroLods, activeMask, out);
}

}  // namespace SoftGL
