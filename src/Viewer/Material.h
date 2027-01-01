/*
 * SoftGLRender
 * @author 	: keith@robot9.me
 *
 */

#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>
#include "Base/Buffer.h"
#include "Base/GLMInc.h"
#include "Base/UUID.h"
#include "Render/Texture.h"

namespace SoftGL {
namespace View {

enum AlphaMode {
  Alpha_Opaque,
  Alpha_Blend,
};

enum ShadingModel {
  Shading_Unknown = 0,
  Shading_BaseColor,
  Shading_BlinnPhong,
  Shading_PBR,
  Shading_Skybox,
  Shading_IBL_Irradiance,
  Shading_IBL_Prefilter,
  Shading_FXAA,
};

enum MaterialTexType {
  MaterialTexType_NONE = 0,

  MaterialTexType_ALBEDO,
  MaterialTexType_NORMAL,
  MaterialTexType_EMISSIVE,
  MaterialTexType_AMBIENT_OCCLUSION,
  MaterialTexType_METAL_ROUGHNESS,

  MaterialTexType_CUBE,
  MaterialTexType_EQUIRECTANGULAR,

  MaterialTexType_IBL_IRRADIANCE,
  MaterialTexType_IBL_PREFILTER,

  MaterialTexType_QUAD_FILTER,

  MaterialTexType_SHADOWMAP,
};

enum UniformBlockType {
  UniformBlock_Scene,
  UniformBlock_Model,
  UniformBlock_Material,
  UniformBlock_QuadFilter,
  UniformBlock_IBLPrefilter,
};

// UBO structs must match GLSL std140 layout (explicitly verified via static_assert).
struct alignas(16) UniformsScene {
  alignas(16) glm::vec3 u_ambientColor;
  alignas(16) glm::vec3 u_cameraPosition;
  alignas(16) glm::vec3 u_pointLightPosition;
  alignas(16) glm::vec3 u_pointLightColor;
};
static_assert(offsetof(UniformsScene, u_ambientColor) == 0, "std140 mismatch");
static_assert(offsetof(UniformsScene, u_cameraPosition) == 16, "std140 mismatch");
static_assert(offsetof(UniformsScene, u_pointLightPosition) == 32, "std140 mismatch");
static_assert(offsetof(UniformsScene, u_pointLightColor) == 48, "std140 mismatch");
static_assert(sizeof(UniformsScene) == 64, "std140 mismatch");

struct alignas(16) UniformsModel {
  glm::uint32_t u_reverseZ;
  alignas(16) glm::mat4 u_modelMatrix;
  alignas(16) glm::mat4 u_modelViewProjectionMatrix;
  alignas(16) glm::mat3 u_inverseTransposeModelMatrix;
  alignas(16) glm::mat4 u_shadowMVPMatrix;
};
static_assert(offsetof(UniformsModel, u_reverseZ) == 0, "std140 mismatch");
static_assert(offsetof(UniformsModel, u_modelMatrix) == 16, "std140 mismatch");
static_assert(offsetof(UniformsModel, u_modelViewProjectionMatrix) == 80, "std140 mismatch");
static_assert(offsetof(UniformsModel, u_inverseTransposeModelMatrix) == 144, "std140 mismatch");
static_assert(offsetof(UniformsModel, u_shadowMVPMatrix) == 192, "std140 mismatch");
static_assert(sizeof(UniformsModel) == 256, "std140 mismatch");

struct alignas(16) UniformsMaterial {
  glm::uint32_t u_enableLight;
  glm::uint32_t u_enableIBL;
  glm::uint32_t u_enableShadow;

  glm::float32_t u_pointSize;
  glm::float32_t u_kSpecular;
  alignas(16) glm::vec4 u_baseColor;
};
static_assert(offsetof(UniformsMaterial, u_enableLight) == 0, "std140 mismatch");
static_assert(offsetof(UniformsMaterial, u_pointSize) == 12, "std140 mismatch");
static_assert(offsetof(UniformsMaterial, u_kSpecular) == 16, "std140 mismatch");
static_assert(offsetof(UniformsMaterial, u_baseColor) == 32, "std140 mismatch");
static_assert(sizeof(UniformsMaterial) == 48, "std140 mismatch");

struct UniformsQuadFilter {
  glm::vec2 u_screenSize;
};

struct UniformsIBLPrefilter {
  glm::float32_t u_srcResolution;
  glm::float32_t u_roughness;
};

// Pure CPU texture asset data (backend-agnostic)
struct TextureData {
  std::string tag;
  size_t width = 0;
  size_t height = 0;
  std::vector<std::shared_ptr<Buffer<RGBA>>> data;
  WrapMode wrapModeU = Wrap_REPEAT;
  WrapMode wrapModeV = Wrap_REPEAT;
  WrapMode wrapModeW = Wrap_REPEAT;
};

// Pure CPU material asset (holds zero GPU / backend handles)
class Material {
 public:
  static const char *shadingModelStr(ShadingModel model);
  static const char *materialTexTypeStr(MaterialTexType usage);
  static const char *samplerDefine(MaterialTexType usage);
  static const char *samplerName(MaterialTexType usage);

 public:
  Material() = default;
  Material(const Material &rhs)
      : id(UUID<Material>().get()),
        shadingModel(rhs.shadingModel),
        doubleSided(rhs.doubleSided),
        alphaMode(rhs.alphaMode),
        baseColor(rhs.baseColor),
        pointSize(rhs.pointSize),
        lineWidth(rhs.lineWidth),
        textureData(rhs.textureData) {}
  Material(Material &&rhs) noexcept = default;

  Material &operator=(const Material &rhs) {
    if (this != &rhs) {
      id = UUID<Material>().get();
      shadingModel = rhs.shadingModel;
      doubleSided = rhs.doubleSided;
      alphaMode = rhs.alphaMode;
      baseColor = rhs.baseColor;
      pointSize = rhs.pointSize;
      lineWidth = rhs.lineWidth;
      textureData = rhs.textureData;
    }
    return *this;
  }
  Material &operator=(Material &&rhs) noexcept = default;
  ~Material() = default;

  void reset() {
    shadingModel = Shading_Unknown;
    doubleSided = false;
    alphaMode = Alpha_Opaque;

    baseColor = glm::vec4(1.f);
    pointSize = 1.f;
    lineWidth = 1.f;

    textureData.clear();
  }

 public:
  int id = UUID<Material>().get();

  ShadingModel shadingModel = Shading_Unknown;
  bool doubleSided = false;
  AlphaMode alphaMode = Alpha_Opaque;

  glm::vec4 baseColor = glm::vec4(1.f);
  float pointSize = 1.f;
  float lineWidth = 1.f;

  std::map<MaterialTexType, TextureData> textureData;
};

}  // namespace View
}  // namespace SoftGL
