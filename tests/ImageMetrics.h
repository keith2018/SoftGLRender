/*
 * SoftGLRender Functional Test - Image Metrics & Comparison Helpers
 */

#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "Base/Buffer.h"
#include "Base/ImageUtils.h"

namespace SoftGL {
namespace Test {

struct ImageStats {
  size_t width = 0;
  size_t height = 0;
  size_t totalPixels = 0;
  size_t nonBgPixels = 0;
  double nonBgRatio = 0.0;
  double meanR = 0.0;
  double meanG = 0.0;
  double meanB = 0.0;
  double lumaStdDev = 0.0;
  uint64_t fnv1aHash = 0;
};

struct ImageDiffMetrics {
  bool sizeMatched = false;
  double rmse = 0.0;
  double mae = 0.0;
  double psnr = 0.0;
  int maxChannelDiff = 0;
  size_t diffPixels = 0;
  double diffPixelRatio = 0.0;
};

inline RGBA clearColorToRGBA(const glm::vec4 &c) {
  auto clampByte = [](float v) -> uint8_t {
    int iv = static_cast<int>(std::round(glm::clamp(v, 0.f, 1.f) * 255.f));
    return static_cast<uint8_t>(glm::clamp(iv, 0, 255));
  };
  return RGBA(clampByte(c.r), clampByte(c.g), clampByte(c.b), clampByte(c.a));
}

inline ImageStats computeImageStats(const Buffer<RGBA> &img, const RGBA &bgColor, int bgTolerance = 2) {
  ImageStats stats{};
  stats.width = img.getWidth();
  stats.height = img.getHeight();
  stats.totalPixels = stats.width * stats.height;
  if (stats.totalPixels == 0) {
    return stats;
  }

  const RGBA *pixels = img.getRawDataPtr();
  double sumR = 0.0, sumG = 0.0, sumB = 0.0;
  double sumLuma = 0.0, sumLumaSq = 0.0;
  uint64_t hash = 14695981039346656037ULL;

  for (size_t i = 0; i < stats.totalPixels; i++) {
    const RGBA &p = pixels[i];
    sumR += p.r;
    sumG += p.g;
    sumB += p.b;

    double luma = 0.299 * p.r + 0.587 * p.g + 0.114 * p.b;
    sumLuma += luma;
    sumLumaSq += luma * luma;

    int dr = std::abs(static_cast<int>(p.r) - static_cast<int>(bgColor.r));
    int dg = std::abs(static_cast<int>(p.g) - static_cast<int>(bgColor.g));
    int db = std::abs(static_cast<int>(p.b) - static_cast<int>(bgColor.b));
    int da = std::abs(static_cast<int>(p.a) - static_cast<int>(bgColor.a));
    if (dr > bgTolerance || dg > bgTolerance || db > bgTolerance || da > bgTolerance) {
      stats.nonBgPixels++;
    }

    hash ^= p.r; hash *= 1099511628211ULL;
    hash ^= p.g; hash *= 1099511628211ULL;
    hash ^= p.b; hash *= 1099511628211ULL;
    hash ^= p.a; hash *= 1099511628211ULL;
  }

  double n = static_cast<double>(stats.totalPixels);
  stats.nonBgRatio = static_cast<double>(stats.nonBgPixels) / n;
  stats.meanR = sumR / n;
  stats.meanG = sumG / n;
  stats.meanB = sumB / n;
  double meanLuma = sumLuma / n;
  double varLuma = std::max(0.0, sumLumaSq / n - meanLuma * meanLuma);
  stats.lumaStdDev = std::sqrt(varLuma);
  stats.fnv1aHash = hash;
  return stats;
}

// Note: rendered Buffer<RGBA> has row 0 at bottom (OpenGL convention), whereas
// PNG files read via ImageUtils::readImageRGBA have row 0 at top.
// Flip rendered buffer vertically when comparing with a PNG loaded from disk.
inline std::shared_ptr<Buffer<RGBA>> flipVertical(const Buffer<RGBA> &src) {
  size_t w = src.getWidth();
  size_t h = src.getHeight();
  auto dst = Buffer<RGBA>::makeDefault(w, h);
  for (size_t y = 0; y < h; y++) {
    const RGBA *srcRow = src.getRawDataPtr() + (h - 1 - y) * w;
    RGBA *dstRow = dst->getRawDataPtr() + y * w;
    std::memcpy(dstRow, srcRow, w * sizeof(RGBA));
  }
  return dst;
}

inline ImageDiffMetrics compareImages(const Buffer<RGBA> &a,
                                      const Buffer<RGBA> &b,
                                      int channelTolerance = 2,
                                      std::shared_ptr<Buffer<RGBA>> *diffVisOut = nullptr) {
  ImageDiffMetrics m{};
  if (a.getWidth() != b.getWidth() || a.getHeight() != b.getHeight()) {
    m.sizeMatched = false;
    return m;
  }
  m.sizeMatched = true;
  size_t w = a.getWidth();
  size_t h = a.getHeight();
  size_t total = w * h;
  if (total == 0) {
    return m;
  }

  std::shared_ptr<Buffer<RGBA>> diffVis;
  if (diffVisOut) {
    diffVis = Buffer<RGBA>::makeDefault(w, h);
  }

  const RGBA *pa = a.getRawDataPtr();
  const RGBA *pb = b.getRawDataPtr();
  double sumSq = 0.0;
  double sumAbs = 0.0;

  for (size_t i = 0; i < total; i++) {
    int dr = std::abs(static_cast<int>(pa[i].r) - static_cast<int>(pb[i].r));
    int dg = std::abs(static_cast<int>(pa[i].g) - static_cast<int>(pb[i].g));
    int db = std::abs(static_cast<int>(pa[i].b) - static_cast<int>(pb[i].b));
    int maxD = std::max(dr, std::max(dg, db));
    if (maxD > m.maxChannelDiff) {
      m.maxChannelDiff = maxD;
    }
    if (maxD > channelTolerance) {
      m.diffPixels++;
    }
    sumSq += static_cast<double>(dr * dr + dg * dg + db * db);
    sumAbs += static_cast<double>(dr + dg + db);

    if (diffVis) {
      // Amplify differences 4x for easy visual inspection.
      auto amp = [](int v) -> uint8_t {
        return static_cast<uint8_t>(std::min(255, v * 4));
      };
      diffVis->getRawDataPtr()[i] = RGBA(amp(dr), amp(dg), amp(db), 255);
    }
  }

  double mse = sumSq / (static_cast<double>(total) * 3.0);
  m.rmse = std::sqrt(mse);
  m.mae = sumAbs / (static_cast<double>(total) * 3.0);
  m.psnr = (mse <= 1e-12) ? 99.99 : (10.0 * std::log10((255.0 * 255.0) / mse));
  m.diffPixelRatio = static_cast<double>(m.diffPixels) / static_cast<double>(total);

  if (diffVisOut) {
    *diffVisOut = diffVis;
  }
  return m;
}

}  // namespace Test
}  // namespace SoftGL
