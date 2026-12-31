/*
 * SoftGLRender
 * @author 	: keith@robot9.me
 *
 */

#pragma once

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
