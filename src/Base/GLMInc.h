/*
 * SoftGLRender
 * @author 	: keith@robot9.me
 *
 */

#pragma once

#define GLM_FORCE_ALIGNED
#define GLM_FORCE_INLINE
#if defined(__AVX2__)
#define GLM_FORCE_AVX2
#elif defined(__aarch64__) || defined(__arm64__) || defined(_M_ARM64) || defined(__ARM_NEON)
#define GLM_FORCE_NEON
#elif defined(__x86_64__) || defined(_M_X64) || defined(__SSE2__) || (defined(_M_IX86_FP) && _M_IX86_FP >= 2)
#define GLM_FORCE_INTRINSICS
#endif
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#if GLM_CONFIG_ALIGNED_GENTYPES == GLM_ENABLE
#include <glm/gtc/type_aligned.hpp>
#else
namespace glm {
using aligned_vec4 = vec4;
}
#endif

using RGBA = glm::u8vec4;
