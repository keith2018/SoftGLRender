/*
 * SoftGLRender
 * @author 	: keith@robot9.me
 *
 */

#pragma once

#include <cstdint>
#include <algorithm>
#include <memory>
#include <string>
#include <utility>
#include <vector>
#include "Base/Buffer.h"
#include "Base/GLMInc.h"
#include "Base/ImageUtils.h"

namespace SoftGL {

enum WrapMode {
  Wrap_REPEAT,
  Wrap_MIRRORED_REPEAT,
  Wrap_CLAMP_TO_EDGE,
  Wrap_CLAMP_TO_BORDER,
};

enum FilterMode {
  Filter_NEAREST,
  Filter_LINEAR,
  Filter_NEAREST_MIPMAP_NEAREST,
  Filter_LINEAR_MIPMAP_NEAREST,
  Filter_NEAREST_MIPMAP_LINEAR,
  Filter_LINEAR_MIPMAP_LINEAR,
};

enum CubeMapFace {
  TEXTURE_CUBE_MAP_POSITIVE_X = 0,
  TEXTURE_CUBE_MAP_NEGATIVE_X = 1,
  TEXTURE_CUBE_MAP_POSITIVE_Y = 2,
  TEXTURE_CUBE_MAP_NEGATIVE_Y = 3,
  TEXTURE_CUBE_MAP_POSITIVE_Z = 4,
  TEXTURE_CUBE_MAP_NEGATIVE_Z = 5,
};

enum BorderColor {
  Border_BLACK = 0,
  Border_WHITE,
};

struct SamplerDesc {
  FilterMode filterMin = Filter_NEAREST;
  FilterMode filterMag = Filter_NEAREST;

  WrapMode wrapS = Wrap_CLAMP_TO_EDGE;
  WrapMode wrapT = Wrap_CLAMP_TO_EDGE;
  WrapMode wrapR = Wrap_CLAMP_TO_EDGE;

  BorderColor borderColor = Border_BLACK;

  bool operator==(const SamplerDesc &rhs) const {
    return filterMin == rhs.filterMin &&
           filterMag == rhs.filterMag &&
           wrapS == rhs.wrapS &&
           wrapT == rhs.wrapT &&
           wrapR == rhs.wrapR &&
           borderColor == rhs.borderColor;
  }

  bool operator!=(const SamplerDesc &rhs) const {
    return !(*this == rhs);
  }
};

enum TextureType {
  TextureType_2D,
  TextureType_CUBE,
};

enum TextureFormat {
  TextureFormat_RGBA8 = 0,    // RGBA8888
  TextureFormat_FLOAT32 = 1,  // Float32 (R32F or D32F depending on usage)
};

enum TextureUsage {
  TextureUsage_Sampler = 1 << 0,
  TextureUsage_UploadData = 1 << 1,
  TextureUsage_AttachmentColor = 1 << 2,
  TextureUsage_AttachmentDepth = 1 << 3,
  TextureUsage_RendererOutput = 1 << 4,
};

struct TextureDesc {
  int width = 0;
  int height = 0;
  TextureType type = TextureType_2D;
  TextureFormat format = TextureFormat_RGBA8;
  uint32_t usage = TextureUsage_Sampler;
  bool useMipmaps = false;
  bool multiSample = false;
  std::string tag;

  TextureDesc() = default;
  TextureDesc(int widthIn, int heightIn, TextureType typeIn, TextureFormat formatIn,
              uint32_t usageIn, bool useMipmapsIn, bool multiSampleIn, std::string tagIn)
      : width(widthIn),
        height(heightIn),
        type(typeIn),
        format(formatIn),
        usage(usageIn),
        useMipmaps(useMipmapsIn),
        multiSample(multiSampleIn),
        tag(std::move(tagIn)) {}
};

class Texture : public TextureDesc {
 public:
  virtual ~Texture() = default;

  inline uint32_t getLevelWidth(uint32_t level) const {
    return static_cast<uint32_t>(std::max(1, width >> level));
  }

  inline uint32_t getLevelHeight(uint32_t level) const {
    return static_cast<uint32_t>(std::max(1, height >> level));
  }

  inline uint32_t getPixelByteSize() const {
    return (format == TextureFormat_FLOAT32) ? sizeof(float) : sizeof(RGBA);
  }

  virtual int getId() const = 0;
  virtual void setSamplerDesc(const SamplerDesc &sampler) {}
  virtual void initImageData() {}
  virtual void setImageData(const std::vector<std::shared_ptr<Buffer<RGBA>>> &buffers) {}
  virtual void setImageData(const std::vector<std::shared_ptr<Buffer<float>>> &buffers) {}

  // Read back pixel data of a given layer & mip level into tightly packed row-major memory.
  // For multi-sampled textures, implementations resolve into dst when possible.
  virtual bool readPixels(uint32_t layer, uint32_t level, void *dst, size_t dstBytes) = 0;

  // Unified PNG dump built on top of readPixels()
  virtual void dumpImage(const char *path, uint32_t layer, uint32_t level) {
    uint32_t levelWidth = getLevelWidth(level);
    uint32_t levelHeight = getLevelHeight(level);
    size_t totalBytes = static_cast<size_t>(levelWidth) * levelHeight * getPixelByteSize();
    if (totalBytes == 0) {
      return;
    }

    std::vector<uint8_t> raw(totalBytes);
    if (!readPixels(layer, level, raw.data(), totalBytes)) {
      return;
    }

    if (format == TextureFormat_FLOAT32) {
      std::vector<RGBA> rgba(static_cast<size_t>(levelWidth) * levelHeight);
      ImageUtils::convertFloatImage(rgba.data(), reinterpret_cast<float *>(raw.data()), levelWidth, levelHeight);
      ImageUtils::writeImage(path, static_cast<int>(levelWidth), static_cast<int>(levelHeight),
                             4, rgba.data(), static_cast<int>(levelWidth) * 4, true);
    } else {
      ImageUtils::writeImage(path, static_cast<int>(levelWidth), static_cast<int>(levelHeight),
                             4, raw.data(), static_cast<int>(levelWidth) * 4, true);
    }
  }
};

}
