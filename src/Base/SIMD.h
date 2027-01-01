/*
 * SoftGLRender
 * @author 	: keith@robot9.me
 *
 */

#pragma once

#include <cmath>
#include <cstdint>
#include <cstring>
#include "GLMInc.h"

#if defined(SOFTGL_SIMD_OPT)
#if defined(__AVX2__) && (defined(__FMA__) || defined(_MSC_VER))
#define SOFTGL_SIMD_X86 1
#include <immintrin.h>
#elif defined(__aarch64__) || defined(__arm64__) || defined(_M_ARM64)
#define SOFTGL_SIMD_NEON 1
#include <arm_neon.h>
#endif
#endif

#ifdef _MSC_VER
#define MM_F32(v, i) v.m128_f32[i]
#else
#define MM_F32(v, i) v[i]
#endif

#define PTR_ADDR(p) ((size_t)(p))

namespace SoftGL {

constexpr float kInv255 = 1.0f / 255.0f;

// ---------------------------------------------------------------------------
// 4-wide SIMD integer & float wrappers (NEON / SSE+AVX2 / scalar fallback)
// ---------------------------------------------------------------------------

#if defined(SOFTGL_SIMD_NEON)

struct SimdI4 {
  int32x4_t v;

  static inline SimdI4 splat(int32_t x) { return {vdupq_n_s32(x)}; }
  static inline SimdI4 load(const int32_t *p) { return {vld1q_s32(p)}; }
  inline void store(int32_t *p) const { vst1q_s32(p, v); }

  inline SimdI4 operator+(SimdI4 o) const { return {vaddq_s32(v, o.v)}; }
  inline SimdI4 operator-(SimdI4 o) const { return {vsubq_s32(v, o.v)}; }
  inline SimdI4 operator*(SimdI4 o) const { return {vmulq_s32(v, o.v)}; }
  inline SimdI4 operator&(SimdI4 o) const { return {vandq_s32(v, o.v)}; }
  inline SimdI4 operator|(SimdI4 o) const { return {vorrq_s32(v, o.v)}; }
  inline SimdI4 operator^(SimdI4 o) const { return {veorq_s32(v, o.v)}; }

  template<int N>
  inline SimdI4 shr() const { return {vshrq_n_s32(v, N)}; }
  template<int N>
  inline SimdI4 shl() const { return {vshlq_n_s32(v, N)}; }

  static inline SimdI4 min(SimdI4 a, SimdI4 b) { return {vminq_s32(a.v, b.v)}; }
  static inline SimdI4 max(SimdI4 a, SimdI4 b) { return {vmaxq_s32(a.v, b.v)}; }
  static inline SimdI4 eq(SimdI4 a, SimdI4 b) { return {vreinterpretq_s32_u32(vceqq_s32(a.v, b.v))}; }
  static inline SimdI4 ge(SimdI4 a, SimdI4 b) { return {vreinterpretq_s32_u32(vcgeq_s32(a.v, b.v))}; }
  static inline SimdI4 lt(SimdI4 a, SimdI4 b) { return {vreinterpretq_s32_u32(vcltq_s32(a.v, b.v))}; }
  static inline SimdI4 select(SimdI4 mask, SimdI4 a, SimdI4 b) {
    return {vbslq_s32(vreinterpretq_u32_s32(mask.v), a.v, b.v)};
  }
  inline bool allTrue() const { return vminvq_u32(vreinterpretq_u32_s32(v)) != 0; }
};

struct SimdF4 {
  float32x4_t v;

  static inline SimdF4 splat(float x) { return {vdupq_n_f32(x)}; }
  static inline SimdF4 load(const float *p) { return {vld1q_f32(p)}; }
  static inline SimdF4 set(float a, float b, float c, float d) {
    alignas(16) float arr[4] = {a, b, c, d};
    return {vld1q_f32(arr)};
  }
  inline void store(float *p) const { vst1q_f32(p, v); }

  inline SimdF4 operator+(SimdF4 o) const { return {vaddq_f32(v, o.v)}; }
  inline SimdF4 operator-(SimdF4 o) const { return {vsubq_f32(v, o.v)}; }
  inline SimdF4 operator*(SimdF4 o) const { return {vmulq_f32(v, o.v)}; }
  inline SimdF4 operator/(SimdF4 o) const { return {vdivq_f32(v, o.v)}; }
  inline SimdF4 operator-() const { return {vnegq_f32(v)}; }

  static inline SimdF4 fma(SimdF4 a, SimdF4 b, SimdF4 c) { return {vfmaq_f32(c.v, a.v, b.v)}; }
  static inline SimdF4 abs(SimdF4 a) { return {vabsq_f32(a.v)}; }
  static inline SimdF4 floor(SimdF4 a) { return {vrndmq_f32(a.v)}; }
  static inline SimdF4 min(SimdF4 a, SimdF4 b) { return {vminq_f32(a.v, b.v)}; }
  static inline SimdF4 max(SimdF4 a, SimdF4 b) { return {vmaxq_f32(a.v, b.v)}; }
  static inline SimdI4 toInt(SimdF4 a) { return {vcvtq_s32_f32(a.v)}; }
  static inline SimdF4 fromInt(SimdI4 a) { return {vcvtq_f32_s32(a.v)}; }
  static inline SimdI4 ge(SimdF4 a, SimdF4 b) { return {vreinterpretq_s32_u32(vcgeq_f32(a.v, b.v))}; }
  static inline SimdI4 gt(SimdF4 a, SimdF4 b) { return {vreinterpretq_s32_u32(vcgtq_f32(a.v, b.v))}; }
  static inline SimdF4 select(SimdI4 mask, SimdF4 a, SimdF4 b) {
    return {vbslq_f32(vreinterpretq_u32_s32(mask.v), a.v, b.v)};
  }
};

#elif defined(SOFTGL_SIMD_X86)

struct SimdI4 {
  __m128i v;

  static inline SimdI4 splat(int32_t x) { return {_mm_set1_epi32(x)}; }
  static inline SimdI4 load(const int32_t *p) { return {_mm_loadu_si128(reinterpret_cast<const __m128i *>(p))}; }
  inline void store(int32_t *p) const { _mm_storeu_si128(reinterpret_cast<__m128i *>(p), v); }

  inline SimdI4 operator+(SimdI4 o) const { return {_mm_add_epi32(v, o.v)}; }
  inline SimdI4 operator-(SimdI4 o) const { return {_mm_sub_epi32(v, o.v)}; }
  inline SimdI4 operator*(SimdI4 o) const { return {_mm_mullo_epi32(v, o.v)}; }
  inline SimdI4 operator&(SimdI4 o) const { return {_mm_and_si128(v, o.v)}; }
  inline SimdI4 operator|(SimdI4 o) const { return {_mm_or_si128(v, o.v)}; }
  inline SimdI4 operator^(SimdI4 o) const { return {_mm_xor_si128(v, o.v)}; }

  template<int N>
  inline SimdI4 shr() const { return {_mm_srai_epi32(v, N)}; }
  template<int N>
  inline SimdI4 shl() const { return {_mm_slli_epi32(v, N)}; }

  static inline SimdI4 min(SimdI4 a, SimdI4 b) { return {_mm_min_epi32(a.v, b.v)}; }
  static inline SimdI4 max(SimdI4 a, SimdI4 b) { return {_mm_max_epi32(a.v, b.v)}; }
  static inline SimdI4 eq(SimdI4 a, SimdI4 b) { return {_mm_cmpeq_epi32(a.v, b.v)}; }
  static inline SimdI4 ge(SimdI4 a, SimdI4 b) { return {_mm_xor_si128(_mm_cmplt_epi32(a.v, b.v), _mm_set1_epi32(-1))}; }
  static inline SimdI4 lt(SimdI4 a, SimdI4 b) { return {_mm_cmplt_epi32(a.v, b.v)}; }
  static inline SimdI4 select(SimdI4 mask, SimdI4 a, SimdI4 b) {
    return {_mm_blendv_epi8(b.v, a.v, mask.v)};
  }
  inline bool allTrue() const { return _mm_movemask_epi8(v) == 0xFFFF; }
};

struct SimdF4 {
  __m128 v;

  static inline SimdF4 splat(float x) { return {_mm_set1_ps(x)}; }
  static inline SimdF4 load(const float *p) { return {_mm_loadu_ps(p)}; }
  static inline SimdF4 set(float a, float b, float c, float d) { return {_mm_set_ps(d, c, b, a)}; }
  inline void store(float *p) const { _mm_storeu_ps(p, v); }

  inline SimdF4 operator+(SimdF4 o) const { return {_mm_add_ps(v, o.v)}; }
  inline SimdF4 operator-(SimdF4 o) const { return {_mm_sub_ps(v, o.v)}; }
  inline SimdF4 operator*(SimdF4 o) const { return {_mm_mul_ps(v, o.v)}; }
  inline SimdF4 operator/(SimdF4 o) const { return {_mm_div_ps(v, o.v)}; }
  inline SimdF4 operator-() const { return {_mm_xor_ps(v, _mm_set1_ps(-0.0f))}; }

  static inline SimdF4 fma(SimdF4 a, SimdF4 b, SimdF4 c) { return {_mm_fmadd_ps(a.v, b.v, c.v)}; }
  static inline SimdF4 abs(SimdF4 a) { return {_mm_andnot_ps(_mm_set1_ps(-0.0f), a.v)}; }
  static inline SimdF4 floor(SimdF4 a) { return {_mm_floor_ps(a.v)}; }
  static inline SimdF4 min(SimdF4 a, SimdF4 b) { return {_mm_min_ps(a.v, b.v)}; }
  static inline SimdF4 max(SimdF4 a, SimdF4 b) { return {_mm_max_ps(a.v, b.v)}; }
  static inline SimdI4 toInt(SimdF4 a) { return {_mm_cvtps_epi32(a.v)}; }
  static inline SimdF4 fromInt(SimdI4 a) { return {_mm_cvtepi32_ps(a.v)}; }
  static inline SimdI4 ge(SimdF4 a, SimdF4 b) { return {_mm_castps_si128(_mm_cmpge_ps(a.v, b.v))}; }
  static inline SimdI4 gt(SimdF4 a, SimdF4 b) { return {_mm_castps_si128(_mm_cmpgt_ps(a.v, b.v))}; }
  static inline SimdF4 select(SimdI4 mask, SimdF4 a, SimdF4 b) {
    return {_mm_blendv_ps(b.v, a.v, _mm_castsi128_ps(mask.v))};
  }
};

#else

struct SimdI4 {
  int32_t v[4];

  static inline SimdI4 splat(int32_t x) { return {{x, x, x, x}}; }
  static inline SimdI4 load(const int32_t *p) { return {{p[0], p[1], p[2], p[3]}}; }
  inline void store(int32_t *p) const { for (int i = 0; i < 4; i++) p[i] = v[i]; }

  inline SimdI4 operator+(SimdI4 o) const { return {{v[0]+o.v[0], v[1]+o.v[1], v[2]+o.v[2], v[3]+o.v[3]}}; }
  inline SimdI4 operator-(SimdI4 o) const { return {{v[0]-o.v[0], v[1]-o.v[1], v[2]-o.v[2], v[3]-o.v[3]}}; }
  inline SimdI4 operator*(SimdI4 o) const { return {{v[0]*o.v[0], v[1]*o.v[1], v[2]*o.v[2], v[3]*o.v[3]}}; }
  inline SimdI4 operator&(SimdI4 o) const { return {{v[0]&o.v[0], v[1]&o.v[1], v[2]&o.v[2], v[3]&o.v[3]}}; }
  inline SimdI4 operator|(SimdI4 o) const { return {{v[0]|o.v[0], v[1]|o.v[1], v[2]|o.v[2], v[3]|o.v[3]}}; }
  inline SimdI4 operator^(SimdI4 o) const { return {{v[0]^o.v[0], v[1]^o.v[1], v[2]^o.v[2], v[3]^o.v[3]}}; }

  template<int N>
  inline SimdI4 shr() const { return {{v[0]>>N, v[1]>>N, v[2]>>N, v[3]>>N}}; }
  template<int N>
  inline SimdI4 shl() const { return {{v[0]<<N, v[1]<<N, v[2]<<N, v[3]<<N}}; }

  static inline SimdI4 min(SimdI4 a, SimdI4 b) { return {{a.v[0]<b.v[0]?a.v[0]:b.v[0], a.v[1]<b.v[1]?a.v[1]:b.v[1], a.v[2]<b.v[2]?a.v[2]:b.v[2], a.v[3]<b.v[3]?a.v[3]:b.v[3]}}; }
  static inline SimdI4 max(SimdI4 a, SimdI4 b) { return {{a.v[0]>b.v[0]?a.v[0]:b.v[0], a.v[1]>b.v[1]?a.v[1]:b.v[1], a.v[2]>b.v[2]?a.v[2]:b.v[2], a.v[3]>b.v[3]?a.v[3]:b.v[3]}}; }
  static inline SimdI4 eq(SimdI4 a, SimdI4 b) { return {{a.v[0]==b.v[0]?-1:0, a.v[1]==b.v[1]?-1:0, a.v[2]==b.v[2]?-1:0, a.v[3]==b.v[3]?-1:0}}; }
  static inline SimdI4 ge(SimdI4 a, SimdI4 b) { return {{a.v[0]>=b.v[0]?-1:0, a.v[1]>=b.v[1]?-1:0, a.v[2]>=b.v[2]?-1:0, a.v[3]>=b.v[3]?-1:0}}; }
  static inline SimdI4 lt(SimdI4 a, SimdI4 b) { return {{a.v[0]<b.v[0]?-1:0, a.v[1]<b.v[1]?-1:0, a.v[2]<b.v[2]?-1:0, a.v[3]<b.v[3]?-1:0}}; }
  static inline SimdI4 select(SimdI4 m, SimdI4 a, SimdI4 b) { return {{m.v[0]?a.v[0]:b.v[0], m.v[1]?a.v[1]:b.v[1], m.v[2]?a.v[2]:b.v[2], m.v[3]?a.v[3]:b.v[3]}}; }
  inline bool allTrue() const { return (v[0] & v[1] & v[2] & v[3]) != 0; }
};

struct SimdF4 {
  float v[4];

  static inline SimdF4 splat(float x) { return {{x, x, x, x}}; }
  static inline SimdF4 load(const float *p) { return {{p[0], p[1], p[2], p[3]}}; }
  static inline SimdF4 set(float a, float b, float c, float d) { return {{a, b, c, d}}; }
  inline void store(float *p) const { for (int i = 0; i < 4; i++) p[i] = v[i]; }

  inline SimdF4 operator+(SimdF4 o) const { return {{v[0]+o.v[0], v[1]+o.v[1], v[2]+o.v[2], v[3]+o.v[3]}}; }
  inline SimdF4 operator-(SimdF4 o) const { return {{v[0]-o.v[0], v[1]-o.v[1], v[2]-o.v[2], v[3]-o.v[3]}}; }
  inline SimdF4 operator*(SimdF4 o) const { return {{v[0]*o.v[0], v[1]*o.v[1], v[2]*o.v[2], v[3]*o.v[3]}}; }
  inline SimdF4 operator/(SimdF4 o) const { return {{v[0]/o.v[0], v[1]/o.v[1], v[2]/o.v[2], v[3]/o.v[3]}}; }
  inline SimdF4 operator-() const { return {{-v[0], -v[1], -v[2], -v[3]}}; }

  static inline SimdF4 fma(SimdF4 a, SimdF4 b, SimdF4 c) { return {{a.v[0]*b.v[0]+c.v[0], a.v[1]*b.v[1]+c.v[1], a.v[2]*b.v[2]+c.v[2], a.v[3]*b.v[3]+c.v[3]}}; }
  static inline SimdF4 abs(SimdF4 a) { return {{std::fabs(a.v[0]), std::fabs(a.v[1]), std::fabs(a.v[2]), std::fabs(a.v[3])}}; }
  static inline SimdF4 floor(SimdF4 a) { return {{std::floor(a.v[0]), std::floor(a.v[1]), std::floor(a.v[2]), std::floor(a.v[3])}}; }
  static inline SimdF4 min(SimdF4 a, SimdF4 b) { return {{a.v[0]<b.v[0]?a.v[0]:b.v[0], a.v[1]<b.v[1]?a.v[1]:b.v[1], a.v[2]<b.v[2]?a.v[2]:b.v[2], a.v[3]<b.v[3]?a.v[3]:b.v[3]}}; }
  static inline SimdF4 max(SimdF4 a, SimdF4 b) { return {{a.v[0]>b.v[0]?a.v[0]:b.v[0], a.v[1]>b.v[1]?a.v[1]:b.v[1], a.v[2]>b.v[2]?a.v[2]:b.v[2], a.v[3]>b.v[3]?a.v[3]:b.v[3]}}; }
  static inline SimdI4 toInt(SimdF4 a) { return {{(int32_t)a.v[0], (int32_t)a.v[1], (int32_t)a.v[2], (int32_t)a.v[3]}}; }
  static inline SimdF4 fromInt(SimdI4 a) { return {{(float)a.v[0], (float)a.v[1], (float)a.v[2], (float)a.v[3]}}; }
  static inline SimdI4 ge(SimdF4 a, SimdF4 b) { return {{a.v[0]>=b.v[0]?-1:0, a.v[1]>=b.v[1]?-1:0, a.v[2]>=b.v[2]?-1:0, a.v[3]>=b.v[3]?-1:0}}; }
  static inline SimdI4 gt(SimdF4 a, SimdF4 b) { return {{a.v[0]>b.v[0]?-1:0, a.v[1]>b.v[1]?-1:0, a.v[2]>b.v[2]?-1:0, a.v[3]>b.v[3]?-1:0}}; }
  static inline SimdF4 select(SimdI4 m, SimdF4 a, SimdF4 b) { return {{m.v[0]?a.v[0]:b.v[0], m.v[1]?a.v[1]:b.v[1], m.v[2]?a.v[2]:b.v[2], m.v[3]?a.v[3]:b.v[3]}}; }
};

#endif

// ---------------------------------------------------------------------------
// Texture filtering SIMD kernels (RGBA8 -> normalized vec4 / RGBA8)
// ---------------------------------------------------------------------------

static inline glm::vec4 simdRgba8ToVec4(RGBA c) {
#if defined(SOFTGL_SIMD_NEON)
  uint32_t raw;
  std::memcpy(&raw, &c, 4);
  uint8x8_t u8 = vreinterpret_u8_u32(vdup_n_u32(raw));
  uint16x8_t u16 = vmovl_u8(u8);
  float32x4_t f = vmulq_n_f32(vcvtq_f32_u32(vmovl_u16(vget_low_u16(u16))), kInv255);
  glm::vec4 out;
  vst1q_f32(&out.x, f);
  return out;
#elif defined(SOFTGL_SIMD_X86)
  uint32_t raw;
  std::memcpy(&raw, &c, 4);
  __m128i u32 = _mm_cvtepu8_epi32(_mm_cvtsi32_si128((int) raw));
  __m128 f = _mm_mul_ps(_mm_cvtepi32_ps(u32), _mm_set1_ps(kInv255));
  glm::vec4 out;
  _mm_storeu_ps(&out.x, f);
  return out;
#else
  return glm::vec4(c.r, c.g, c.b, c.a) * kInv255;
#endif
}

// Bilinear filter of 4 RGBA8 texels directly to float4 scaled by `scale` (default 1/255).
static inline glm::vec4 simdBilinearRGBA8(RGBA c00, RGBA c10, RGBA c01, RGBA c11,
                                          float ux, float uy, float scale = kInv255) {
#if defined(SOFTGL_SIMD_NEON)
  uint32_t p00, p10, p01, p11;
  std::memcpy(&p00, &c00, 4);
  std::memcpy(&p10, &c10, 4);
  std::memcpy(&p01, &c01, 4);
  std::memcpy(&p11, &c11, 4);
  uint32x2_t r0u = vset_lane_u32(p10, vdup_n_u32(p00), 1);
  uint32x2_t r1u = vset_lane_u32(p11, vdup_n_u32(p01), 1);
  uint16x8_t r0 = vmovl_u8(vreinterpret_u8_u32(r0u));
  uint16x8_t r1 = vmovl_u8(vreinterpret_u8_u32(r1u));

  float32x4_t f00 = vcvtq_f32_u32(vmovl_u16(vget_low_u16(r0)));
  float32x4_t f10 = vcvtq_f32_u32(vmovl_u16(vget_high_u16(r0)));
  float32x4_t f01 = vcvtq_f32_u32(vmovl_u16(vget_low_u16(r1)));
  float32x4_t f11 = vcvtq_f32_u32(vmovl_u16(vget_high_u16(r1)));

  float32x4_t top = vfmaq_n_f32(f00, vsubq_f32(f10, f00), ux);
  float32x4_t bot = vfmaq_n_f32(f01, vsubq_f32(f11, f01), ux);
  float32x4_t res = vmulq_n_f32(vfmaq_n_f32(top, vsubq_f32(bot, top), uy), scale);
  glm::vec4 out;
  vst1q_f32(&out.x, res);
  return out;
#elif defined(SOFTGL_SIMD_X86)
  uint32_t p00, p10, p01, p11;
  std::memcpy(&p00, &c00, 4);
  std::memcpy(&p10, &c10, 4);
  std::memcpy(&p01, &c01, 4);
  std::memcpy(&p11, &c11, 4);
  // Pack (c00, c01) and (c10, c11) so one AVX2 FMA blends both rows in parallel.
  __m128i left8 = _mm_set_epi32(0, 0, (int) p01, (int) p00);
  __m128i right8 = _mm_set_epi32(0, 0, (int) p11, (int) p10);
  __m256 left = _mm256_cvtepi32_ps(_mm256_cvtepu8_epi32(left8));
  __m256 right = _mm256_cvtepi32_ps(_mm256_cvtepu8_epi32(right8));
  __m256 horiz = _mm256_fmadd_ps(_mm256_sub_ps(right, left), _mm256_set1_ps(ux), left);
  __m128 top = _mm256_castps256_ps128(horiz);
  __m128 bot = _mm256_extractf128_ps(horiz, 1);
  __m128 res = _mm_mul_ps(_mm_fmadd_ps(_mm_sub_ps(bot, top), _mm_set1_ps(uy), top), _mm_set1_ps(scale));
  glm::vec4 out;
  _mm_storeu_ps(&out.x, res);
  return out;
#else
  glm::vec4 f00(c00.r, c00.g, c00.b, c00.a);
  glm::vec4 f10(c10.r, c10.g, c10.b, c10.a);
  glm::vec4 f01(c01.r, c01.g, c01.b, c01.a);
  glm::vec4 f11(c11.r, c11.g, c11.b, c11.a);
  glm::vec4 top = f00 + (f10 - f00) * ux;
  glm::vec4 bot = f01 + (f11 - f01) * ux;
  return (top + (bot - top) * uy) * scale;
#endif
}

// Fast bilinear filter when row0[0..1] and row1[0..1] are contiguous pairs in memory.
static inline glm::vec4 simdBilinearRGBA8Rows(const RGBA *row0, const RGBA *row1,
                                              float ux, float uy, float scale = kInv255) {
#if defined(SOFTGL_SIMD_NEON)
  uint16x8_t r0 = vmovl_u8(vld1_u8(reinterpret_cast<const uint8_t *>(row0)));
  uint16x8_t r1 = vmovl_u8(vld1_u8(reinterpret_cast<const uint8_t *>(row1)));

  float32x4_t f00 = vcvtq_f32_u32(vmovl_u16(vget_low_u16(r0)));
  float32x4_t f10 = vcvtq_f32_u32(vmovl_u16(vget_high_u16(r0)));
  float32x4_t f01 = vcvtq_f32_u32(vmovl_u16(vget_low_u16(r1)));
  float32x4_t f11 = vcvtq_f32_u32(vmovl_u16(vget_high_u16(r1)));

  float32x4_t top = vfmaq_n_f32(f00, vsubq_f32(f10, f00), ux);
  float32x4_t bot = vfmaq_n_f32(f01, vsubq_f32(f11, f01), ux);
  float32x4_t res = vmulq_n_f32(vfmaq_n_f32(top, vsubq_f32(bot, top), uy), scale);
  glm::vec4 out;
  vst1q_f32(&out.x, res);
  return out;
#elif defined(SOFTGL_SIMD_X86)
  __m128i r0 = _mm_loadl_epi64(reinterpret_cast<const __m128i *>(row0));
  __m128i r1 = _mm_loadl_epi64(reinterpret_cast<const __m128i *>(row1));
  __m128i left8 = _mm_unpacklo_epi32(r0, r1);
  __m128i right8 = _mm_unpacklo_epi32(_mm_srli_si128(r0, 4), _mm_srli_si128(r1, 4));
  __m256 left = _mm256_cvtepi32_ps(_mm256_cvtepu8_epi32(left8));
  __m256 right = _mm256_cvtepi32_ps(_mm256_cvtepu8_epi32(right8));
  __m256 horiz = _mm256_fmadd_ps(_mm256_sub_ps(right, left), _mm256_set1_ps(ux), left);
  __m128 top = _mm256_castps256_ps128(horiz);
  __m128 bot = _mm256_extractf128_ps(horiz, 1);
  __m128 res = _mm_mul_ps(_mm_fmadd_ps(_mm_sub_ps(bot, top), _mm_set1_ps(uy), top), _mm_set1_ps(scale));
  glm::vec4 out;
  _mm_storeu_ps(&out.x, res);
  return out;
#else
  return simdBilinearRGBA8(row0[0], row0[1], row1[0], row1[1], ux, uy, scale);
#endif
}

static inline glm::vec4 simdLerpVec4(const glm::vec4 &a, const glm::vec4 &b, float t) {
#if defined(SOFTGL_SIMD_NEON)
  float32x4_t va = vld1q_f32(&a.x);
  float32x4_t vb = vld1q_f32(&b.x);
  float32x4_t res = vfmaq_n_f32(va, vsubq_f32(vb, va), t);
  glm::vec4 out;
  vst1q_f32(&out.x, res);
  return out;
#elif defined(SOFTGL_SIMD_X86)
  __m128 va = _mm_loadu_ps(&a.x);
  __m128 vb = _mm_loadu_ps(&b.x);
  __m128 res = _mm_fmadd_ps(_mm_sub_ps(vb, va), _mm_set1_ps(t), va);
  glm::vec4 out;
  _mm_storeu_ps(&out.x, res);
  return out;
#else
  return a + (b - a) * t;
#endif
}

// ---------------------------------------------------------------------------
// 2x2 RGBA8 mipmap box-filter row downsampler
// ---------------------------------------------------------------------------

static inline void simdDownsampleRow2x2RGBA8(RGBA *dst, const RGBA *src0, const RGBA *src1, int outWidth) {
  int x = 0;
#if defined(SOFTGL_SIMD_NEON)
  const uint8_t *s0 = reinterpret_cast<const uint8_t *>(src0);
  const uint8_t *s1 = reinterpret_cast<const uint8_t *>(src1);
  uint8_t *d = reinterpret_cast<uint8_t *>(dst);
  for (; x + 4 <= outWidth; x += 4) {
    // Load 8 RGBA pixels (32 bytes) per source row as even/odd 32-bit pixel streams.
    uint32x4x2_t p0 = vld2q_u32(reinterpret_cast<const uint32_t *>(s0 + x * 8));
    uint32x4x2_t p1 = vld2q_u32(reinterpret_cast<const uint32_t *>(s1 + x * 8));
    uint8x16_t a0 = vreinterpretq_u8_u32(p0.val[0]);
    uint8x16_t b0 = vreinterpretq_u8_u32(p0.val[1]);
    uint8x16_t a1 = vreinterpretq_u8_u32(p1.val[0]);
    uint8x16_t b1 = vreinterpretq_u8_u32(p1.val[1]);

    uint16x8_t lo = vaddq_u16(vaddl_u8(vget_low_u8(a0), vget_low_u8(b0)),
                              vaddl_u8(vget_low_u8(a1), vget_low_u8(b1)));
    uint16x8_t hi = vaddq_u16(vaddl_u8(vget_high_u8(a0), vget_high_u8(b0)),
                              vaddl_u8(vget_high_u8(a1), vget_high_u8(b1)));
    uint8x16_t res = vcombine_u8(vrshrn_n_u16(lo, 2), vrshrn_n_u16(hi, 2));
    vst1q_u8(d + x * 4, res);
  }
#elif defined(SOFTGL_SIMD_X86)
  const __m256i maskEven = _mm256_setr_epi8(
      0, 1, 2, 3, 8, 9, 10, 11, -1, -1, -1, -1, -1, -1, -1, -1,
      0, 1, 2, 3, 8, 9, 10, 11, -1, -1, -1, -1, -1, -1, -1, -1);
  const __m256i maskOdd = _mm256_setr_epi8(
      4, 5, 6, 7, 12, 13, 14, 15, -1, -1, -1, -1, -1, -1, -1, -1,
      4, 5, 6, 7, 12, 13, 14, 15, -1, -1, -1, -1, -1, -1, -1, -1);
  const __m256i round2 = _mm256_set1_epi16(2);
  for (; x + 4 <= outWidth; x += 4) {
    __m256i r0 = _mm256_loadu_si256(reinterpret_cast<const __m256i *>(src0 + x * 2));
    __m256i r1 = _mm256_loadu_si256(reinterpret_cast<const __m256i *>(src1 + x * 2));
    __m256i e0 = _mm256_cvtepu8_epi16(_mm256_castsi256_si128(_mm256_permute4x64_epi64(_mm256_shuffle_epi8(r0, maskEven), 0xD8)));
    __m256i o0 = _mm256_cvtepu8_epi16(_mm256_castsi256_si128(_mm256_permute4x64_epi64(_mm256_shuffle_epi8(r0, maskOdd), 0xD8)));
    __m256i e1 = _mm256_cvtepu8_epi16(_mm256_castsi256_si128(_mm256_permute4x64_epi64(_mm256_shuffle_epi8(r1, maskEven), 0xD8)));
    __m256i o1 = _mm256_cvtepu8_epi16(_mm256_castsi256_si128(_mm256_permute4x64_epi64(_mm256_shuffle_epi8(r1, maskOdd), 0xD8)));
    __m256i sum = _mm256_srli_epi16(_mm256_add_epi16(_mm256_add_epi16(_mm256_add_epi16(e0, o0), _mm256_add_epi16(e1, o1)), round2), 2);
    __m128i packed = _mm_packus_epi16(_mm256_castsi256_si128(sum), _mm256_extracti128_si256(sum, 1));
    _mm_storeu_si128(reinterpret_cast<__m128i *>(dst + x), packed);
  }
#endif
  for (; x < outWidth; x++) {
    const RGBA &a = src0[x * 2];
    const RGBA &b = src0[x * 2 + 1];
    const RGBA &c = src1[x * 2];
    const RGBA &e = src1[x * 2 + 1];
    dst[x] = RGBA(
        (uint8_t) (((uint32_t) a.r + b.r + c.r + e.r + 2u) >> 2),
        (uint8_t) (((uint32_t) a.g + b.g + c.g + e.g + 2u) >> 2),
        (uint8_t) (((uint32_t) a.b + b.b + c.b + e.b + 2u) >> 2),
        (uint8_t) (((uint32_t) a.a + b.a + c.a + e.a + 2u) >> 2));
  }
}

// ---------------------------------------------------------------------------
// 3x3 Shadow PCF SIMD kernel (requires cx >= 1 && cx + 1 < w && cy >= 1 && cy + 1 < h)
// ---------------------------------------------------------------------------

static inline float simdShadowPCF3x3(const float *data, size_t stride, int cx, int cy,
                                     float threshold, bool reverseZ) {
  const float *r0 = data + (size_t) (cy - 1) * stride + (cx - 1);
  const float *r1 = r0 + stride;
  const float *r2 = r1 + stride;
#if defined(SOFTGL_SIMD_NEON)
  static const uint32_t kMask3Arr[4] = {1u, 1u, 1u, 0u};
  uint32x4_t mask3 = vld1q_u32(kMask3Arr);
  float32x4_t th = vdupq_n_f32(threshold);
  float32x4_t v0 = vld1q_f32(r0);
  float32x4_t v1 = vld1q_f32(r1);
  // Load r2 safely without reading past row end: r2[0..2] plus r2[2] in lane 3.
  float32x2_t v2lo = vld1_f32(r2);
  float32x2_t v2hi = vdup_n_f32(r2[2]);
  float32x4_t v2 = vcombine_f32(v2lo, v2hi);

  uint32x4_t c0, c1, c2;
  if (reverseZ) {
    c0 = vandq_u32(vcltq_f32(th, v0), mask3);
    c1 = vandq_u32(vcltq_f32(th, v1), mask3);
    c2 = vandq_u32(vcltq_f32(th, v2), mask3);
  } else {
    c0 = vandq_u32(vcgtq_f32(th, v0), mask3);
    c1 = vandq_u32(vcgtq_f32(th, v1), mask3);
    c2 = vandq_u32(vcgtq_f32(th, v2), mask3);
  }
  uint32_t hits = vaddvq_u32(vaddq_u32(vaddq_u32(c0, c1), c2));
  return (float) hits * (1.0f / 9.0f);
#elif defined(SOFTGL_SIMD_X86)
  __m128 th = _mm_set1_ps(threshold);
  __m128 v0 = _mm_loadu_ps(r0);
  __m128 v1 = _mm_loadu_ps(r1);
  __m128 v2 = _mm_set_ps(0.0f, r2[2], r2[1], r2[0]);
  int m0, m1, m2;
  if (reverseZ) {
    m0 = _mm_movemask_ps(_mm_cmplt_ps(th, v0)) & 0x7;
    m1 = _mm_movemask_ps(_mm_cmplt_ps(th, v1)) & 0x7;
    m2 = _mm_movemask_ps(_mm_cmplt_ps(th, v2)) & 0x7;
  } else {
    m0 = _mm_movemask_ps(_mm_cmpgt_ps(th, v0)) & 0x7;
    m1 = _mm_movemask_ps(_mm_cmpgt_ps(th, v1)) & 0x7;
    m2 = _mm_movemask_ps(_mm_cmpgt_ps(th, v2)) & 0x7;
  }
  static const uint8_t kPop3[8] = {0, 1, 1, 2, 1, 2, 2, 3};
  return (float) (kPop3[m0] + kPop3[m1] + kPop3[m2]) * (1.0f / 9.0f);
#else
  float shadow = 0.0f;
  if (reverseZ) {
    shadow += (threshold < r0[0]) + (threshold < r0[1]) + (threshold < r0[2]);
    shadow += (threshold < r1[0]) + (threshold < r1[1]) + (threshold < r1[2]);
    shadow += (threshold < r2[0]) + (threshold < r2[1]) + (threshold < r2[2]);
  } else {
    shadow += (threshold > r0[0]) + (threshold > r0[1]) + (threshold > r0[2]);
    shadow += (threshold > r1[0]) + (threshold > r1[1]) + (threshold > r1[2]);
    shadow += (threshold > r2[0]) + (threshold > r2[1]) + (threshold > r2[2]);
  }
  return shadow * (1.0f / 9.0f);
#endif
}

}  // namespace SoftGL
