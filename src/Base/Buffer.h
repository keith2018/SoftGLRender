/*
 * SoftGLRender
 * @author 	: keith@robot9.me
 *
 */

#pragma once

#include <cstdint>
#include "GLMInc.h"
#include "MemoryUtils.h"

namespace SoftGL {

enum BufferLayout {
  Layout_Linear,
  Layout_Tiled,
  Layout_Morton,
};

template<typename T>
class Buffer {
 public:
  static std::shared_ptr<Buffer<T>> makeDefault(size_t w, size_t h);
  static std::shared_ptr<Buffer<T>> makeLayout(size_t w, size_t h, BufferLayout layout);

  virtual void initLayout() {
    innerWidth_ = width_;
    innerHeight_ = height_;
  }

  virtual inline size_t convertIndex(size_t x, size_t y) const {
    return x + y * innerWidth_;
  }

  virtual BufferLayout getLayout() const {
    return Layout_Linear;
  }

  void create(size_t w, size_t h, const uint8_t *data = nullptr) {
    if (w > 0 && h > 0) {
      if (width_ == w && height_ == h) {
        return;
      }
      width_ = w;
      height_ = h;

      initLayout();
      dataSize_ = innerWidth_ * innerHeight_;
      data_ = MemoryUtils::makeBuffer<T>(dataSize_, data);
    }
  }

  virtual void destroy() {
    width_ = 0;
    height_ = 0;
    innerWidth_ = 0;
    innerHeight_ = 0;
    dataSize_ = 0;
    data_ = nullptr;
  }

  inline T *getRawDataPtr() const {
    return data_.get();
  }

  inline size_t getRawDataSize() const {
    return dataSize_;
  }

  inline size_t getRawDataBytesSize() const {
    return dataSize_ * sizeof(T);
  }

  inline bool empty() const {
    return data_ == nullptr;
  }

  inline size_t getWidth() const {
    return width_;
  }

  inline size_t getHeight() const {
    return height_;
  }

  inline size_t getInnerWidth() const {
    return innerWidth_;
  }

  inline size_t getTileWidth() const {
    return tileWidth_;
  }

  inline bool isLinear() const {
    return layout_ == Layout_Linear;
  }

  inline bool isTiled() const {
    return layout_ == Layout_Tiled;
  }

  static inline size_t tiled4x4Index(size_t x, size_t y, size_t tileWidth) {
    return (((y >> 2) * tileWidth + (x >> 2)) << 4) | ((y & 3) << 2) | (x & 3);
  }

  static std::shared_ptr<Buffer<T>> makeTiled4x4FromLinear(const Buffer<T> &src);

  inline T *get(size_t x, size_t y) {
    T *ptr = data_.get();
    if (ptr != nullptr && x < width_ && y < height_) {
      if (layout_ == Layout_Linear) {
        return &ptr[x + y * innerWidth_];
      }
      if (layout_ == Layout_Tiled) {
        return &ptr[tiled4x4Index(x, y, tileWidth_)];
      }
      return &ptr[convertIndex(x, y)];
    }
    return nullptr;
  }

  inline void set(size_t x, size_t y, const T &pixel) {
    T *ptr = data_.get();
    if (ptr != nullptr && x < width_ && y < height_) {
      if (layout_ == Layout_Linear) {
        ptr[x + y * innerWidth_] = pixel;
      } else if (layout_ == Layout_Tiled) {
        ptr[tiled4x4Index(x, y, tileWidth_)] = pixel;
      } else {
        ptr[convertIndex(x, y)] = pixel;
      }
    }
  }

  void copyRawDataTo(T *out, bool flip_y = false) const {
    T *ptr = data_.get();
    if (ptr != nullptr) {
      if (!flip_y) {
        memcpy(out, ptr, dataSize_ * sizeof(T));
      } else {
        for (int i = 0; i < innerHeight_; i++) {
          memcpy(out + innerWidth_ * i, ptr + innerWidth_ * (innerHeight_ - 1 - i),
                 innerWidth_ * sizeof(T));
        }
      }
    }
  }

  inline void clear() const {
    T *ptr = data_.get();
    if (ptr != nullptr) {
      memset(ptr, 0, dataSize_ * sizeof(T));
    }
  }

  inline void setAll(T val) const {
    T *ptr = data_.get();
    if (ptr != nullptr) {
      for (int i = 0; i < dataSize_; i++) {
        ptr[i] = val;
      }
    }
  }

 protected:
  size_t width_ = 0;
  size_t height_ = 0;
  size_t innerWidth_ = 0;
  size_t innerHeight_ = 0;
  size_t tileWidth_ = 0;
  std::shared_ptr<T> data_ = nullptr;
  size_t dataSize_ = 0;
  BufferLayout layout_ = Layout_Linear;
};

template<typename T>
class TiledBuffer : public Buffer<T> {
 public:

  void initLayout() override {
    this->layout_ = Layout_Tiled;
    this->tileWidth_ = (this->width_ + tileSize_ - 1) / tileSize_;
    tileHeight_ = (this->height_ + tileSize_ - 1) / tileSize_;
    this->innerWidth_ = this->tileWidth_ * tileSize_;
    this->innerHeight_ = tileHeight_ * tileSize_;
  }

  inline size_t convertIndex(size_t x, size_t y) const override {
    return Buffer<T>::tiled4x4Index(x, y, this->tileWidth_);
  }

  BufferLayout getLayout() const override {
    return Layout_Tiled;
  }

 private:
  const static int tileSize_ = 4;   // 4 x 4
  const static int bits_ = 2;       // tileSize_ = 2^bits_
  size_t tileHeight_ = 0;
};

template<typename T>
class MortonBuffer : public Buffer<T> {
 public:

  void initLayout() override {
    this->layout_ = Layout_Morton;
    tileWidth_ = (this->width_ + tileSize_ - 1) / tileSize_;
    tileHeight_ = (this->height_ + tileSize_ - 1) / tileSize_;
    this->innerWidth_ = tileWidth_ * tileSize_;
    this->innerHeight_ = tileHeight_ * tileSize_;
  }

  /**
   * Ref: https://gist.github.com/JarkkoPFC/0e4e599320b0cc7ea92df45fb416d79a
   */
  static inline uint16_t encode16_morton2(uint8_t x_, uint8_t y_) {
    uint32_t res = x_ | (uint32_t(y_) << 16);
    res = (res | (res << 4)) & 0x0f0f0f0f;
    res = (res | (res << 2)) & 0x33333333;
    res = (res | (res << 1)) & 0x55555555;
    return uint16_t(res | (res >> 15));
  }

  inline size_t convertIndex(size_t x, size_t y) const override {
    uint16_t tileX = x >> bits_;              // x / tileSize_
    uint16_t tileY = y >> bits_;              // y / tileSize_
    uint16_t inTileX = x & (tileSize_ - 1);   // x % tileSize_
    uint16_t inTileY = y & (tileSize_ - 1);   // y % tileSize_

    uint16_t mortonIndex = encode16_morton2(inTileX, inTileY);

    return ((tileY * tileWidth_ + tileX) << bits_ << bits_) + mortonIndex;
  }

  BufferLayout getLayout() const override {
    return Layout_Morton;
  }

 private:
  const static int tileSize_ = 32;  // 32 x 32
  const static int bits_ = 5;       // tileSize_ = 2^bits_
  size_t tileWidth_ = 0;
  size_t tileHeight_ = 0;
};

template<typename T>
std::shared_ptr<Buffer<T>> Buffer<T>::makeDefault(size_t w, size_t h) {
  std::shared_ptr<Buffer<T>> ret = nullptr;
#if SOFTGL_TEXTURE_TILED
  ret = std::make_shared<TiledBuffer<T>>();
#elif SOFTGL_TEXTURE_MORTON
  ret = std::make_shared<MortonBuffer<T>>();
#else
  ret = std::make_shared<Buffer<T>>();
#endif
  ret->create(w, h);
  return ret;
}

template<typename T>
std::shared_ptr<Buffer<T>> Buffer<T>::makeLayout(size_t w, size_t h, BufferLayout layout) {
  std::shared_ptr<Buffer<T>> ret = nullptr;
  switch (layout) {
    case Layout_Tiled:
      ret = std::make_shared<TiledBuffer<T>>();
      break;
    case Layout_Morton:
      ret = std::make_shared<MortonBuffer<T>>();
      break;
    case Layout_Linear:
    default:
      ret = std::make_shared<Buffer<T>>();
      break;
  }

  ret->create(w, h);
  return ret;
}

template<typename T>
std::shared_ptr<Buffer<T>> Buffer<T>::makeTiled4x4FromLinear(const Buffer<T> &src) {
  size_t w = src.getWidth();
  size_t h = src.getHeight();
  auto dst = makeLayout(w, h, Layout_Tiled);
  const T *srcData = src.getRawDataPtr();
  T *dstData = dst->getRawDataPtr();
  if (!srcData || !dstData) {
    return dst;
  }

  size_t srcStride = src.getInnerWidth();
  size_t tileW = dst->getTileWidth();
  size_t tileH = (h + 3) >> 2;
  for (size_t ty = 0; ty < tileH; ty++) {
    size_t yBase = ty << 2;
    size_t yCount = (yBase + 4 <= h) ? 4 : (h - yBase);
    for (size_t tx = 0; tx < tileW; tx++) {
      size_t xBase = tx << 2;
      size_t xCount = (xBase + 4 <= w) ? 4 : (w - xBase);
      T *tileDst = dstData + ((ty * tileW + tx) << 4);
      for (size_t ly = 0; ly < yCount; ly++) {
        const T *srcRow = srcData + (yBase + ly) * srcStride + xBase;
        std::memcpy(tileDst + (ly << 2), srcRow, xCount * sizeof(T));
      }
    }
  }
  return dst;
}

}
