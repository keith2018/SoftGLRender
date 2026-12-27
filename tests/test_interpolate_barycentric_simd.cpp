/*
 * Regression test for RendererSoft::interpolateBarycentricSIMD SSE tail bound.
 *
 * Build & run (from repository root):
 *   g++ -std=c++11 -O3 -mavx2 -mfma -DSOFTGL_SIMD_OPT -fno-access-control \
 *     -Ithird_party/glm -Ithird_party/md5 -Ithird_party/stb/include -Isrc \
 *     tests/test_interpolate_barycentric_simd.cpp \
 *     src/Render/Software/RendererSoft.cpp src/Base/Logger.cpp \
 *     src/Base/Geometry.cpp src/Base/ImageUtils.cpp \
 *     -lpthread -o /tmp/test_interp_simd && /tmp/test_interp_simd
 */

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "Render/Software/RendererSoft.h"

static uint32_t floatBits(float x) {
  uint32_t u = 0;
  std::memcpy(&u, &x, sizeof(u));
  return u;
}

static float refFmaDot3(float a, float b, float c, float bc0, float bc1, float bc2) {
  float s = a * bc0;
  s = std::fma(b, bc1, s);
  s = std::fma(c, bc2, s);
  return s;
}

int main() {
  SoftGL::RendererSoft renderer;
  const size_t maxN = 64;
  alignas(32) float in0[maxN], in1[maxN], in2[maxN], out[maxN];
  const float *varsIn[3] = {in0, in1, in2};

  int failures = 0;

  // 1) Signed-zero preservation across the AVX2 and SSE FMA loops.
  //    With all inputs -0.0 and weights +1.0, mul(-0.0, 1.0) == -0.0 and
  //    fma(-0.0, 1.0, -0.0) == -0.0 (0x80000000).
  //    When the SSE tail is skipped (elemCnt >= 12, elemCnt % 8 >= 4),
  //    execution falls through to the scalar loop starting at +0.0 and
  //    produces +0.0 (0x00000000) instead of matching the AVX2/SSE FMA lanes.
  const size_t tailSizes[] = {12, 13, 14, 15, 20, 21, 22, 23, 28, 36, 44, 60};
  for (size_t n : tailSizes) {
    for (size_t i = 0; i < maxN; i++) {
      in0[i] = -0.0f;
      in1[i] = -0.0f;
      in2[i] = -0.0f;
      out[i] = 1.0f;
    }
    glm::aligned_vec4 bc(1.0f, 1.0f, 1.0f, 0.0f);
    renderer.interpolateBarycentricSIMD(out, varsIn, n, bc);

    size_t sseStart = n & ~size_t(7);
    size_t sseEnd = sseStart + ((n - sseStart) & ~size_t(3));
    for (size_t i = 0; i < sseEnd; i++) {
      if (floatBits(out[i]) != 0x80000000u) {
        if (failures < 16) {
          std::printf("FAIL signed-zero n=%zu i=%zu: got 0x%08x, expected 0x80000000\n",
                      n, i, floatBits(out[i]));
        }
        failures++;
      }
    }
    // Elements at or past n must remain untouched.
    for (size_t i = n; i < maxN; i++) {
      if (floatBits(out[i]) != floatBits(1.0f)) {
        std::printf("FAIL sentinel n=%zu i=%zu: got 0x%08x, expected 0x%08x\n",
                    n, i, floatBits(out[i]), floatBits(1.0f));
        failures++;
      }
    }
  }

  // 2) Exact match against scalar FMA reference across all lengths 0..64.
  for (size_t n = 0; n <= maxN; n++) {
    for (size_t i = 0; i < maxN; i++) {
      in0[i] = float(i + 1) * 0.33333334f - 4.0f;
      in1[i] = float(maxN - i) * 0.2173913f - 3.0f;
      in2[i] = float(int(i) - 32) * 0.14285715f;
      out[i] = 999.0f;
    }
    glm::aligned_vec4 bc(0.25f, 0.5f, 0.25f, 0.0f);
    renderer.interpolateBarycentricSIMD(out, varsIn, n, bc);

    for (size_t i = 0; i < n; i++) {
      float expected = refFmaDot3(in0[i], in1[i], in2[i], bc[0], bc[1], bc[2]);
      if (floatBits(out[i]) != floatBits(expected)) {
        if (failures < 16) {
          std::printf("FAIL value n=%zu i=%zu: got 0x%08x, expected 0x%08x\n",
                      n, i, floatBits(out[i]), floatBits(expected));
        }
        failures++;
      }
    }
    for (size_t i = n; i < maxN; i++) {
      if (floatBits(out[i]) != floatBits(999.0f)) {
        std::printf("FAIL tail-guard n=%zu i=%zu: got 0x%08x, expected 0x%08x\n",
                    n, i, floatBits(out[i]), floatBits(999.0f));
        failures++;
      }
    }
  }

  if (failures == 0) {
    std::printf("PASS: interpolateBarycentricSIMD SSE tail regression checks passed.\n");
    return 0;
  }
  std::printf("FAIL: %d mismatch(es).\n", failures);
  return 1;
}
