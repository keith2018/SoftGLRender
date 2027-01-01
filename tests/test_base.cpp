/*
 * SoftGLRender Unit Tests - Base Utilities & Math
 */

#include <gtest/gtest.h>

#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <set>
#include <thread>
#include <vector>

#include "Base/Buffer.h"
#include "Base/FileUtils.h"
#include "Base/Geometry.h"
#include "Base/HashUtils.h"
#include "Base/ImageUtils.h"
#include "Base/MemoryUtils.h"
#include "Base/SIMD.h"
#include "Base/StringUtils.h"
#include "Base/ThreadPool.h"
#include "Base/UUID.h"

namespace SoftGL {
namespace {

// ---------------------------------------------------------------------------
// Buffer<T> (Linear, Tiled 4x4, Morton 32x32)
// ---------------------------------------------------------------------------

TEST(BufferTest, LinearSetGetClearAndCopy) {
  auto buf = Buffer<RGBA>::makeLayout(7, 5, Layout_Linear);
  ASSERT_NE(buf, nullptr);
  EXPECT_TRUE(buf->isLinear());
  EXPECT_FALSE(buf->isTiled());
  EXPECT_EQ(buf->getWidth(), 7u);
  EXPECT_EQ(buf->getHeight(), 5u);

  for (size_t y = 0; y < 5; y++) {
    for (size_t x = 0; x < 7; x++) {
      buf->set(x, y, RGBA(x * 10, y * 20, x + y, 255));
    }
  }
  for (size_t y = 0; y < 5; y++) {
    for (size_t x = 0; x < 7; x++) {
      RGBA *p = buf->get(x, y);
      ASSERT_NE(p, nullptr);
      EXPECT_EQ(*p, RGBA(x * 10, y * 20, x + y, 255));
    }
  }
  EXPECT_EQ(buf->get(7, 0), nullptr);
  EXPECT_EQ(buf->get(0, 5), nullptr);

  // Flip-Y raw copy
  std::vector<RGBA> flipped(35);
  buf->copyRawDataTo(flipped.data(), true);
  EXPECT_EQ(flipped[0], *buf->get(0, 4));
  EXPECT_EQ(flipped[4 * 7 + 6], *buf->get(6, 0));

  // setAll & clear
  buf->setAll(RGBA(1, 2, 3, 4));
  EXPECT_EQ(*buf->get(3, 2), RGBA(1, 2, 3, 4));
  buf->clear();
  EXPECT_EQ(*buf->get(3, 2), RGBA(0, 0, 0, 0));
}

TEST(BufferTest, TiledAndMortonLayoutFidelity) {
  const size_t W = 37, H = 29;  // non-multiple of tile size
  auto linear = Buffer<RGBA>::makeLayout(W, H, Layout_Linear);
  auto tiled = Buffer<RGBA>::makeLayout(W, H, Layout_Tiled);
  auto morton = Buffer<RGBA>::makeLayout(W, H, Layout_Morton);

  EXPECT_EQ(tiled->getLayout(), Layout_Tiled);
  EXPECT_TRUE(tiled->isTiled());
  EXPECT_EQ(morton->getLayout(), Layout_Morton);

  for (size_t y = 0; y < H; y++) {
    for (size_t x = 0; x < W; x++) {
      RGBA c(static_cast<uint8_t>(x * 5), static_cast<uint8_t>(y * 7), static_cast<uint8_t>((x ^ y) & 0xFF), 255);
      linear->set(x, y, c);
      tiled->set(x, y, c);
      morton->set(x, y, c);
    }
  }

  auto converted = Buffer<RGBA>::makeTiled4x4FromLinear(*linear);
  ASSERT_NE(converted, nullptr);
  EXPECT_TRUE(converted->isTiled());

  for (size_t y = 0; y < H; y++) {
    for (size_t x = 0; x < W; x++) {
      RGBA expected = *linear->get(x, y);
      EXPECT_EQ(*tiled->get(x, y), expected);
      EXPECT_EQ(*morton->get(x, y), expected);
      EXPECT_EQ(*converted->get(x, y), expected);
    }
  }
}

// ---------------------------------------------------------------------------
// Geometry (BoundingBox, Plane, Frustum)
// ---------------------------------------------------------------------------

TEST(GeometryTest, BoundingBoxOperations) {
  BoundingBox a(glm::vec3(0.f, 0.f, 0.f), glm::vec3(2.f, 2.f, 2.f));
  BoundingBox b(glm::vec3(1.f, 1.f, 1.f), glm::vec3(3.f, 3.f, 3.f));
  BoundingBox c(glm::vec3(5.f, 5.f, 5.f), glm::vec3(6.f, 6.f, 6.f));

  EXPECT_TRUE(a.intersects(b));
  EXPECT_TRUE(b.intersects(a));
  EXPECT_FALSE(a.intersects(c));

  BoundingBox merged = a;
  merged.merge(b);
  EXPECT_EQ(merged.min, glm::vec3(0.f));
  EXPECT_EQ(merged.max, glm::vec3(3.f));

  glm::mat4 translate(1.f);
  translate[3] = glm::vec4(10.f, -5.f, 2.f, 1.f);
  BoundingBox t = a.transform(translate);
  EXPECT_NEAR(t.min.x, 10.f, 1e-5f);
  EXPECT_NEAR(t.min.y, -5.f, 1e-5f);
  EXPECT_NEAR(t.max.z, 4.f, 1e-5f);
}

TEST(GeometryTest, PlaneIntersections) {
  Plane plane;
  plane.set(glm::vec3(0.f, 1.f, 0.f), glm::vec3(0.f, 2.f, 0.f));

  EXPECT_NEAR(plane.distance(glm::vec3(0.f, 5.f, 0.f)), 3.f, 1e-5f);
  EXPECT_EQ(plane.intersects(glm::vec3(0.f, 3.f, 0.f)), Plane::Intersects_Front);
  EXPECT_EQ(plane.intersects(glm::vec3(0.f, 2.f, 0.f)), Plane::Intersects_Tangent);
  EXPECT_EQ(plane.intersects(glm::vec3(0.f, 1.f, 0.f)), Plane::Intersects_Back);

  EXPECT_EQ(plane.intersects(glm::vec3(0.f, 0.f, 0.f), glm::vec3(0.f, 4.f, 0.f)), Plane::Intersects_Cross);
  EXPECT_EQ(plane.intersects(glm::vec3(0.f, 3.f, 0.f), glm::vec3(0.f, 5.f, 0.f)), Plane::Intersects_Front);

  BoundingBox crossingBox(glm::vec3(-1.f, 0.f, -1.f), glm::vec3(1.f, 4.f, 1.f));
  BoundingBox frontBox(glm::vec3(-1.f, 3.f, -1.f), glm::vec3(1.f, 5.f, 1.f));
  BoundingBox backBox(glm::vec3(-1.f, -2.f, -1.f), glm::vec3(1.f, 1.f, 1.f));

  EXPECT_EQ(plane.intersects(crossingBox), Plane::Intersects_Cross);
  EXPECT_EQ(plane.intersects(frontBox), Plane::Intersects_Front);
  EXPECT_EQ(plane.intersects(backBox), Plane::Intersects_Back);
}

// ---------------------------------------------------------------------------
// MemoryUtils
// ---------------------------------------------------------------------------

TEST(MemoryUtilsTest, AlignedAllocationAndSize) {
  EXPECT_EQ(MemoryUtils::alignedSize(0), 0u);
  EXPECT_EQ(MemoryUtils::alignedSize(1), static_cast<size_t>(SOFTGL_ALIGNMENT));
  EXPECT_EQ(MemoryUtils::alignedSize(SOFTGL_ALIGNMENT), static_cast<size_t>(SOFTGL_ALIGNMENT));
  EXPECT_EQ(MemoryUtils::alignedSize(SOFTGL_ALIGNMENT + 1), static_cast<size_t>(SOFTGL_ALIGNMENT * 2));

  // Invalid non-power-of-two alignment must return nullptr
  EXPECT_EQ(MemoryUtils::alignedMalloc(64, 3), nullptr);

  auto ptr = MemoryUtils::makeAlignedBuffer<float>(37);
  ASSERT_NE(ptr, nullptr);
  EXPECT_EQ(reinterpret_cast<uintptr_t>(ptr.get()) % SOFTGL_ALIGNMENT, 0u);
  ptr.get()[0] = 1.5f;
  ptr.get()[36] = 2.5f;
  EXPECT_FLOAT_EQ(ptr.get()[36], 2.5f);

  EXPECT_EQ(MemoryUtils::makeAlignedBuffer<float>(0), nullptr);
  EXPECT_EQ(MemoryUtils::makeBuffer<uint8_t>(0), nullptr);
}

// ---------------------------------------------------------------------------
// HashUtils & StringUtils
// ---------------------------------------------------------------------------

TEST(HashUtilsTest, MD5StandardVectorsAndHashCombine) {
  // RFC 1321 standard MD5 test vectors
  EXPECT_EQ(HashUtils::getHashMD5(""), "d41d8cd98f00b204e9800998ecf8427e");
  EXPECT_EQ(HashUtils::getHashMD5("abc"), "900150983cd24fb0d6963f7d28e17f72");
  EXPECT_EQ(HashUtils::getHashMD5("message digest"), "f96b697d7cb7938d525a2f31aaf161d0");

  size_t s1 = 0, s2 = 0;
  HashUtils::hashCombine(s1, 42);
  HashUtils::hashCombine(s1, std::string("hello"));
  HashUtils::hashCombine(s2, 42);
  HashUtils::hashCombine(s2, std::string("hello"));
  EXPECT_EQ(s1, s2);

  size_t s3 = 0;
  HashUtils::hashCombine(s3, 43);
  HashUtils::hashCombine(s3, std::string("hello"));
  EXPECT_NE(s1, s3);

  uint32_t words[2] = {0x12345678u, 0x9abcdef0u};
  EXPECT_EQ(HashUtils::murmur3(words, 2, 0), HashUtils::murmur3(words, 2, 0));
  EXPECT_NE(HashUtils::murmur3(words, 2, 0), HashUtils::murmur3(words, 2, 1));
}

TEST(StringUtilsTest, StartsWithAndEndsWith) {
  EXPECT_TRUE(StringUtils::startsWith("SoftGLRender", "Soft"));
  EXPECT_TRUE(StringUtils::startsWith("SoftGLRender", ""));
  EXPECT_FALSE(StringUtils::startsWith("Soft", "SoftGL"));

  EXPECT_TRUE(StringUtils::endsWith("model.gltf", ".gltf"));
  EXPECT_TRUE(StringUtils::endsWith("model.gltf", ""));
  EXPECT_FALSE(StringUtils::endsWith(".obj", "long.obj"));
}

// ---------------------------------------------------------------------------
// UUID thread safety
// ---------------------------------------------------------------------------

struct TestUUIDTag {};

TEST(UUIDTest, ThreadSafeUniqueIds) {
  constexpr int kThreads = 4;
  constexpr int kPerThread = 500;
  std::vector<std::vector<int>> results(kThreads, std::vector<int>(kPerThread));
  std::vector<std::thread> threads;

  for (int t = 0; t < kThreads; t++) {
    threads.emplace_back([&, t]() {
      for (int i = 0; i < kPerThread; i++) {
        UUID<TestUUIDTag> id;
        results[t][i] = id.get();
      }
    });
  }
  for (auto &th : threads) {
    th.join();
  }

  std::set<int> uniqueIds;
  for (const auto &vec : results) {
    for (int id : vec) {
      EXPECT_TRUE(uniqueIds.insert(id).second) << "Duplicate UUID detected: " << id;
    }
  }
  EXPECT_EQ(uniqueIds.size(), static_cast<size_t>(kThreads * kPerThread));
}

// ---------------------------------------------------------------------------
// ThreadPool
// ---------------------------------------------------------------------------

TEST(ThreadPoolTest, ParallelForAndPushTask) {
  ThreadPool pool(4);
  EXPECT_EQ(pool.getThreadCnt(), 4u);

  // parallelFor with 0, 1, and many elements
  std::atomic<int> sum{0};
  pool.parallelFor(0, [&](size_t, size_t) { sum.fetch_add(1); });
  EXPECT_EQ(sum.load(), 0);

  pool.parallelFor(1, [&](size_t i, size_t) { sum.fetch_add(static_cast<int>(i + 10)); });
  EXPECT_EQ(sum.load(), 10);

  sum.store(0);
  const size_t N = 2000;
  std::vector<int> flags(N, 0);
  pool.parallelFor(N, [&](size_t i, size_t tid) {
    EXPECT_LE(tid, pool.getThreadCnt());
    flags[i] = static_cast<int>(i * 2 + 1);
    sum.fetch_add(static_cast<int>(i));
  });
  for (size_t i = 0; i < N; i++) {
    EXPECT_EQ(flags[i], static_cast<int>(i * 2 + 1));
  }
  EXPECT_EQ(sum.load(), static_cast<int>(N * (N - 1) / 2));

  // pushTask + waitTasksFinish
  std::atomic<int> taskDone{0};
  for (int i = 0; i < 64; i++) {
    pool.pushTask([&](size_t) { taskDone.fetch_add(1); });
  }
  pool.waitTasksFinish();
  EXPECT_EQ(taskDone.load(), 64);
}

// ---------------------------------------------------------------------------
// SIMD kernels
// ---------------------------------------------------------------------------

TEST(SIMDTest, SimdF4AndSimdI4Operations) {
  SimdF4 a = SimdF4::set(1.5f, -2.25f, 3.75f, 0.0f);
  SimdF4 b = SimdF4::set(2.0f, 4.0f, -1.0f, 5.0f);
  SimdF4 c = SimdF4::splat(1.0f);

  alignas(16) float out[4];
  SimdF4::fma(a, b, c).store(out);
  EXPECT_FLOAT_EQ(out[0], 4.0f);
  EXPECT_FLOAT_EQ(out[1], -8.0f);
  EXPECT_FLOAT_EQ(out[2], -2.75f);
  EXPECT_FLOAT_EQ(out[3], 1.0f);

  SimdF4::floor(a).store(out);
  EXPECT_FLOAT_EQ(out[0], 1.0f);
  EXPECT_FLOAT_EQ(out[1], -3.0f);
  EXPECT_FLOAT_EQ(out[2], 3.0f);
  EXPECT_FLOAT_EQ(out[3], 0.0f);

  SimdF4::abs(a).store(out);
  EXPECT_FLOAT_EQ(out[1], 2.25f);

  SimdI4 mask = SimdF4::gt(a, SimdF4::splat(0.f));
  SimdF4::select(mask, a, b).store(out);
  EXPECT_FLOAT_EQ(out[0], 1.5f);
  EXPECT_FLOAT_EQ(out[1], 4.0f);
  EXPECT_FLOAT_EQ(out[2], 3.75f);
  EXPECT_FLOAT_EQ(out[3], 5.0f);
}

TEST(SIMDTest, Rgba8BilinearAndDownsample) {
  RGBA c00(0, 100, 200, 255);
  RGBA c10(100, 100, 200, 255);
  RGBA c01(0, 200, 200, 255);
  RGBA c11(100, 200, 200, 255);

  glm::vec4 mid = simdBilinearRGBA8(c00, c10, c01, c11, 0.5f, 0.5f);
  EXPECT_NEAR(mid.r, 50.f / 255.f, 1e-4f);
  EXPECT_NEAR(mid.g, 150.f / 255.f, 1e-4f);
  EXPECT_NEAR(mid.b, 200.f / 255.f, 1e-4f);
  EXPECT_NEAR(mid.a, 1.0f, 1e-4f);

  // Row-pair version must match scalar-4 version
  RGBA row0[2] = {c00, c10};
  RGBA row1[2] = {c01, c11};
  glm::vec4 midRows = simdBilinearRGBA8Rows(row0, row1, 0.25f, 0.75f);
  glm::vec4 midRef = simdBilinearRGBA8(c00, c10, c01, c11, 0.25f, 0.75f);
  EXPECT_NEAR(midRows.r, midRef.r, 1e-5f);
  EXPECT_NEAR(midRows.g, midRef.g, 1e-5f);
  EXPECT_NEAR(midRows.b, midRef.b, 1e-5f);
  EXPECT_NEAR(midRows.a, midRef.a, 1e-5f);

  // 2x2 downsample row (test both SIMD 4-pixel chunk + scalar tail)
  const int outW = 6;
  std::vector<RGBA> s0(outW * 2, RGBA(100, 40, 200, 255));
  std::vector<RGBA> s1(outW * 2, RGBA(140, 80, 240, 255));
  std::vector<RGBA> dst(outW);
  simdDownsampleRow2x2RGBA8(dst.data(), s0.data(), s1.data(), outW);
  for (int i = 0; i < outW; i++) {
    EXPECT_EQ(dst[i], RGBA(120, 60, 220, 255));
  }
}

TEST(SIMDTest, ShadowPCF3x3NormalAndReverseZ) {
  float depth[5 * 5];
  for (int i = 0; i < 25; i++) depth[i] = 0.5f;
  // Make 3 pixels in the 3x3 around (2,2) closer than 0.5 (depth = 0.2)
  depth[1 * 5 + 1] = 0.2f;
  depth[2 * 5 + 2] = 0.2f;
  depth[3 * 5 + 3] = 0.2f;

  // Normal Z: threshold 0.4 > depth 0.2 -> 3 hits out of 9
  EXPECT_NEAR(simdShadowPCF3x3(depth, 5, 2, 2, 0.4f, false), 3.0f / 9.0f, 1e-5f);
  // Reverse Z: threshold 0.4 < depth 0.5 -> 6 hits out of 9
  EXPECT_NEAR(simdShadowPCF3x3(depth, 5, 2, 2, 0.4f, true), 6.0f / 9.0f, 1e-5f);
}

// ---------------------------------------------------------------------------
// ImageUtils
// ---------------------------------------------------------------------------

TEST(ImageUtilsTest, ConvertFloatImageAndPngRoundTrip) {
  float src[4] = {0.0f, 0.25f, 0.75f, 1.0f};
  RGBA dst[4];
  ImageUtils::convertFloatImage(dst, src, 2, 2);
  EXPECT_EQ(dst[0].r, 0);
  EXPECT_NEAR(dst[1].r, 63, 1);
  EXPECT_NEAR(dst[2].r, 191, 1);
  EXPECT_EQ(dst[3].r, 255);
  EXPECT_EQ(dst[3].a, 255);

  const std::string tmpPath = "./test_roundtrip_tmp.png";
  RGBA pixels[4] = {
      RGBA(255, 0, 0, 255),
      RGBA(0, 255, 0, 255),
      RGBA(0, 0, 255, 255),
      RGBA(128, 64, 32, 255),
  };
  ImageUtils::writeImage(tmpPath.c_str(), 2, 2, 4, pixels, 2 * 4, false);
  auto loaded = ImageUtils::readImageRGBA(tmpPath);
  ASSERT_NE(loaded, nullptr);
  EXPECT_EQ(loaded->getWidth(), 2u);
  EXPECT_EQ(loaded->getHeight(), 2u);
  EXPECT_EQ(*loaded->get(0, 0), pixels[0]);
  EXPECT_EQ(*loaded->get(1, 0), pixels[1]);
  EXPECT_EQ(*loaded->get(0, 1), pixels[2]);
  EXPECT_EQ(*loaded->get(1, 1), pixels[3]);
  std::remove(tmpPath.c_str());
}

}  // namespace
}  // namespace SoftGL
