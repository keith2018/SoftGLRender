/*
 * SoftGLRender
 * @author 	: keith@robot9.me
 *
 */

#pragma once

#include <cstdint>
#include <cstring>
#include <fstream>
#include "Base/Buffer.h"
#include "Base/UUID.h"
#include "Render/Texture.h"

namespace SoftGL {

#define SOFT_MS_CNT 4

template<typename T>
class ImageBufferSoft {
 public:
  ImageBufferSoft() = default;

  ImageBufferSoft(int w, int h, int samples = 1) {
    width = w;
    height = h;
    multiSample = samples > 1;
    sampleCnt = samples;

    if (samples == 1) {
      buffer = Buffer<T>::makeDefault(w, h);
    } else if (samples == 4) {
      bufferMs4x = Buffer<glm::tvec4<T>>::makeDefault(w, h);
    } else {
      LOGE("create color buffer failed: sample count %d not supported", samples);
    }
  }

  explicit ImageBufferSoft(const std::shared_ptr<Buffer<T>> &buf) {
    width = (int) buf->getWidth();
    height = (int) buf->getHeight();
    multiSample = false;
    sampleCnt = 1;
    buffer = buf;
  }

 public:
  std::shared_ptr<Buffer<T>> buffer;
  std::shared_ptr<Buffer<glm::tvec4<T>>> bufferMs4x;

  int width = 0;
  int height = 0;
  bool multiSample = false;
  int sampleCnt = 1;
};

template<typename T>
class TextureImageSoft {
 public:
  inline int getWidth() const {
    return empty() ? 0 : levels[0]->width;
  }

  inline int getHeight() const {
    return empty() ? 0 : levels[0]->height;
  }

  inline bool empty() const {
    return levels.empty();
  }

  inline std::shared_ptr<ImageBufferSoft<T>> &getBuffer(uint32_t level = 0) {
    return levels[level];
  }

  inline const std::shared_ptr<ImageBufferSoft<T>> &getBuffer(uint32_t level = 0) const {
    return levels[level];
  }

  void generateMipmap(bool sample = true);

 public:
  std::vector<std::shared_ptr<ImageBufferSoft<T>>> levels;
};

template<typename T>
class TextureSoft : public Texture {
 public:
  explicit TextureSoft(const TextureDesc &desc) {
    width = desc.width;
    height = desc.height;
    type = desc.type;
    format = desc.format;
    usage = desc.usage;
    useMipmaps = desc.useMipmaps;
    multiSample = desc.multiSample;
    tag = desc.tag;

    layerCount_ = (type == TextureType_CUBE) ? 6 : 1;
    images_.resize(layerCount_);
  }

  int getId() const override {
    return uuid_.get();
  }

  void setSamplerDesc(const SamplerDesc &sampler) override {
    samplerDesc_ = sampler;
  }

  void setImageData(const std::vector<std::shared_ptr<Buffer<T>>> &buffers) override {
    if (multiSample) {
      LOGE("setImageData not support: multi sample texture");
      return;
    }
    if (buffers.size() < layerCount_ || !buffers[0]) {
      LOGE("setImageData error: invalid buffer count");
      return;
    }
    if (width != (int) buffers[0]->getWidth() || height != (int) buffers[0]->getHeight()) {
      LOGE("setImageData error: size not match");
      return;
    }

    const bool readOnlySampler =
        (usage & (TextureUsage_AttachmentColor | TextureUsage_AttachmentDepth | TextureUsage_RendererOutput)) == 0;

    for (uint32_t i = 0; i < layerCount_; i++) {
      images_[i].levels.resize(1);
      images_[i].levels[0] = std::make_shared<ImageBufferSoft<T>>(buffers[i]);

      if (useMipmaps) {
        images_[i].generateMipmap();
      }

      // Swizzle large read-only mip levels (>= 256x256) into 4x4 tiles for cache locality.
      if (readOnlySampler) {
        for (auto &lvl : images_[i].levels) {
          if (lvl && lvl->buffer && lvl->buffer->isLinear() &&
              lvl->width >= 256 && lvl->height >= 256) {
            lvl->buffer = Buffer<T>::makeTiled4x4FromLinear(*lvl->buffer);
          }
        }
      }
    }
  }

  void initImageData() override {
    for (auto &image : images_) {
      image.levels.resize(1);
      image.levels[0] = std::make_shared<ImageBufferSoft<T>>(width, height, multiSample ? SOFT_MS_CNT : 1);
      if (useMipmaps) {
        image.generateMipmap(false);
      }
    }
  }

  bool readPixels(uint32_t layer, uint32_t level, void *dst, size_t dstBytes) override {
    if (!dst || layer >= layerCount_ || level >= images_[layer].levels.size()) {
      return false;
    }
    auto &imgBuf = images_[layer].levels[level];
    if (!imgBuf) {
      return false;
    }

    size_t w = static_cast<size_t>(imgBuf->width);
    size_t h = static_cast<size_t>(imgBuf->height);
    size_t needed = w * h * sizeof(T);
    if (dstBytes < needed) {
      return false;
    }

    T *out = reinterpret_cast<T *>(dst);
    // Prefer resolved single-sample buffer when available
    if (imgBuf->buffer) {
      if (imgBuf->buffer->isLinear() && imgBuf->buffer->getInnerWidth() == w) {
        std::memcpy(out, imgBuf->buffer->getRawDataPtr(), needed);
      } else {
        for (size_t y = 0; y < h; y++) {
          for (size_t x = 0; x < w; x++) {
            T *p = imgBuf->buffer->get(x, y);
            out[y * w + x] = p ? *p : T(0);
          }
        }
      }
      return true;
    }

    // Fallback: average 4x MSAA samples on readback (e.g. MSAA depth buffer)
    if (imgBuf->multiSample && imgBuf->bufferMs4x) {
      const float invCnt = 1.f / static_cast<float>(imgBuf->sampleCnt);
      for (size_t y = 0; y < h; y++) {
        for (size_t x = 0; x < w; x++) {
          auto *ms = imgBuf->bufferMs4x->get(x, y);
          if (!ms) {
            out[y * w + x] = T(0);
            continue;
          }
          out[y * w + x] = averageSamples(*ms, imgBuf->sampleCnt, invCnt);
        }
      }
      return true;
    }

    return false;
  }

  inline const SamplerDesc &getSamplerDesc() const {
    return samplerDesc_;
  }

  inline TextureImageSoft<T> &getImage(uint32_t layer = 0) {
    return images_[layer];
  }

  inline void getBorderColor(float &ret) const {
    ret = glm::clamp(cvtBorderColor(samplerDesc_.borderColor).r, 0.f, 1.f);
  }

  inline void getBorderColor(RGBA &ret) const {
    ret = glm::clamp(cvtBorderColor(samplerDesc_.borderColor) * 255.f, {0, 0, 0, 0}, {255, 255, 255, 255});
  }

  bool loadFromFile(const char *path) {
    std::ifstream file(path, std::ios::in | std::ios::binary);
    if (!file.is_open()) {
      LOGE("failed to open file: %s", path);
      return false;
    }

    for (uint32_t i = 0; i < layerCount_; i++) {
      auto &layer = images_[i];
      for (size_t level = 0; level < layer.levels.size(); level++) {
        auto &img = layer.getBuffer(static_cast<uint32_t>(level));
        if (multiSample) {
          file.read((char *) img->bufferMs4x->getRawDataPtr(), img->bufferMs4x->getRawDataBytesSize());
        } else {
          file.read((char *) img->buffer->getRawDataPtr(), img->buffer->getRawDataBytesSize());
        }
      }
    }

    if (!file) {
      LOGE("failed to read file: %s", path);
      return false;
    }
    return true;
  }

  void storeToFile(const char *path) {
    std::ofstream file(path, std::ios::out | std::ios::binary);
    if (!file.is_open()) {
      LOGE("failed to open file: %s", path);
      return;
    }

    for (uint32_t i = 0; i < layerCount_; i++) {
      auto &layer = images_[i];
      for (size_t level = 0; level < layer.levels.size(); level++) {
        auto &img = layer.getBuffer(static_cast<uint32_t>(level));
        if (multiSample) {
          file.write((char *) img->bufferMs4x->getRawDataPtr(), img->bufferMs4x->getRawDataBytesSize());
        } else {
          file.write((char *) img->buffer->getRawDataPtr(), img->buffer->getRawDataBytesSize());
        }
      }
    }
  }

 protected:
  static inline RGBA averageSamples(const glm::tvec4<RGBA> &ms, int cnt, float invCnt) {
    glm::vec4 acc(0.f);
    for (int s = 0; s < cnt; s++) {
      acc += glm::vec4(ms[s]);
    }
    return RGBA(acc * invCnt);
  }

  static inline float averageSamples(const glm::tvec4<float> &ms, int cnt, float invCnt) {
    float acc = 0.f;
    for (int s = 0; s < cnt; s++) {
      acc += (&ms.x)[s];
    }
    return acc * invCnt;
  }

  static inline glm::vec4 cvtBorderColor(BorderColor color) {
    return (color == Border_WHITE) ? glm::vec4(1.f) : glm::vec4(0.f);
  }

 protected:
  UUID<TextureSoft<T>> uuid_;
  SamplerDesc samplerDesc_;
  std::vector<TextureImageSoft<T>> images_;
  uint32_t layerCount_ = 1;
};

}
