/*
 * SoftGLRender
 * @author 	: keith@robot9.me
 *
 */

#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <unordered_map>

#include "Base/GLMInc.h"
#include "Base/HashUtils.h"
#include "Camera.h"
#include "Config.h"
#include "Environment.h"
#include "Model.h"
#include "QuadFilter.h"
#include "Render/Renderer.h"

namespace SoftGL {
namespace View {

// Diagnostic snapshot of Viewer-owned GPU caches (useful for debugging & tests)
struct ViewerGpuCacheStats {
  size_t modelVaoCount = 0;
  size_t modelTextureCount = 0;
  size_t modelMaterialCount = 0;
  size_t staticVaoCount = 0;
  size_t staticMaterialCount = 0;
  size_t programCount = 0;
  size_t pipelineCount = 0;
  bool hasFxaaResources = false;
  bool hasSkyboxEnv = false;
  bool hasIblResources = false;
};

class Viewer {
 public:
  Viewer(Config &config, Camera &camera) : config_(config), cameraMain_(camera) {}
  virtual ~Viewer();

  virtual bool create(int width, int height, int outTexId);
  virtual void resize(int width, int height);
  virtual void destroy();

  virtual void configRenderer();
  virtual void drawFrame(DemoScene &scene);
  virtual int swapBuffer() = 0;

  void waitRenderIdle();
  void resetReverseZ();

  ViewerGpuCacheStats getGpuCacheStats() const;

  // used by RenderDoc to capture frames
  virtual void *getDevicePointer() { return nullptr; }

 protected:
  virtual std::shared_ptr<Renderer> createRenderer() = 0;
  virtual bool loadShaders(ShaderProgram &program, ShadingModel shading) = 0;
  virtual void onBeforeRecreateMainTargets();

 private:
  // ---- Strong-typed cache keys (zero hash-collision ambiguity) ----
  struct TextureCacheKey {
    std::string tag;
    TextureType type = TextureType_2D;
    WrapMode wrapS = Wrap_REPEAT;
    WrapMode wrapT = Wrap_REPEAT;
    WrapMode wrapR = Wrap_REPEAT;
    bool mipmaps = false;

    bool operator==(const TextureCacheKey &rhs) const {
      return type == rhs.type &&
             wrapS == rhs.wrapS &&
             wrapT == rhs.wrapT &&
             wrapR == rhs.wrapR &&
             mipmaps == rhs.mipmaps &&
             tag == rhs.tag;
    }
  };

  struct TextureCacheKeyHash {
    size_t operator()(const TextureCacheKey &k) const {
      size_t seed = 0;
      HashUtils::hashCombine(seed, k.tag);
      HashUtils::hashCombine(seed, static_cast<int>(k.type));
      HashUtils::hashCombine(seed, static_cast<int>(k.wrapS));
      HashUtils::hashCombine(seed, static_cast<int>(k.wrapT));
      HashUtils::hashCombine(seed, static_cast<int>(k.wrapR));
      HashUtils::hashCombine(seed, k.mipmaps);
      return seed;
    }
  };

  struct MaterialCacheKey {
    int materialId = -1;
    ShadingModel shading = Shading_Unknown;

    MaterialCacheKey() = default;
    MaterialCacheKey(int materialIdIn, ShadingModel shadingIn)
        : materialId(materialIdIn), shading(shadingIn) {}

    bool operator==(const MaterialCacheKey &rhs) const {
      return materialId == rhs.materialId && shading == rhs.shading;
    }
  };

  struct MaterialCacheKeyHash {
    size_t operator()(const MaterialCacheKey &k) const {
      size_t seed = 0;
      HashUtils::hashCombine(seed, k.materialId);
      HashUtils::hashCombine(seed, static_cast<int>(k.shading));
      return seed;
    }
  };

  struct ShaderProgramCacheKey {
    ShadingModel shading = Shading_Unknown;
    std::set<std::string> defines;

    ShaderProgramCacheKey() = default;
    ShaderProgramCacheKey(ShadingModel shadingIn, const std::set<std::string> &definesIn)
        : shading(shadingIn), defines(definesIn) {}

    bool operator==(const ShaderProgramCacheKey &rhs) const {
      return shading == rhs.shading && defines == rhs.defines;
    }
  };

  struct ShaderProgramCacheKeyHash {
    size_t operator()(const ShaderProgramCacheKey &k) const {
      size_t seed = 0;
      HashUtils::hashCombine(seed, static_cast<int>(k.shading));
      for (const auto &def : k.defines) {
        HashUtils::hashCombine(seed, def);
      }
      return seed;
    }
  };

  struct PipelineStatesCacheKey {
    RenderStates rs;

    PipelineStatesCacheKey() = default;
    explicit PipelineStatesCacheKey(const RenderStates &rsIn) : rs(rsIn) {}

    bool operator==(const PipelineStatesCacheKey &rhs) const {
      const auto &a = rs;
      const auto &b = rhs.rs;
      return a.blend == b.blend &&
             a.blendParams.blendFuncRgb == b.blendParams.blendFuncRgb &&
             a.blendParams.blendSrcRgb == b.blendParams.blendSrcRgb &&
             a.blendParams.blendDstRgb == b.blendParams.blendDstRgb &&
             a.blendParams.blendFuncAlpha == b.blendParams.blendFuncAlpha &&
             a.blendParams.blendSrcAlpha == b.blendParams.blendSrcAlpha &&
             a.blendParams.blendDstAlpha == b.blendParams.blendDstAlpha &&
             a.depthTest == b.depthTest &&
             a.depthMask == b.depthMask &&
             a.depthFunc == b.depthFunc &&
             a.cullFace == b.cullFace &&
             a.primitiveType == b.primitiveType &&
             a.polygonMode == b.polygonMode &&
             a.lineWidth == b.lineWidth;
    }
  };

  struct PipelineStatesCacheKeyHash {
    size_t operator()(const PipelineStatesCacheKey &k) const {
      const auto &rs = k.rs;
      size_t seed = 0;
      HashUtils::hashCombine(seed, rs.blend);
      HashUtils::hashCombine(seed, static_cast<int>(rs.blendParams.blendFuncRgb));
      HashUtils::hashCombine(seed, static_cast<int>(rs.blendParams.blendSrcRgb));
      HashUtils::hashCombine(seed, static_cast<int>(rs.blendParams.blendDstRgb));
      HashUtils::hashCombine(seed, static_cast<int>(rs.blendParams.blendFuncAlpha));
      HashUtils::hashCombine(seed, static_cast<int>(rs.blendParams.blendSrcAlpha));
      HashUtils::hashCombine(seed, static_cast<int>(rs.blendParams.blendDstAlpha));
      HashUtils::hashCombine(seed, rs.depthTest);
      HashUtils::hashCombine(seed, rs.depthMask);
      HashUtils::hashCombine(seed, static_cast<int>(rs.depthFunc));
      HashUtils::hashCombine(seed, rs.cullFace);
      HashUtils::hashCombine(seed, static_cast<int>(rs.primitiveType));
      HashUtils::hashCombine(seed, static_cast<int>(rs.polygonMode));
      HashUtils::hashCombine(seed, rs.lineWidth);
      return seed;
    }
  };

  // ---- Viewer-owned GPU resource wrappers ----
  struct VaoEntry {
    std::shared_ptr<VertexArrayObject> vao;
    uint64_t version = 0;
  };

  struct MaterialRenderState {
    ShadingModel shadingModel = Shading_Unknown;
    std::shared_ptr<ShaderProgram> shaderProgram;
    std::shared_ptr<ShaderResources> shaderResources;

    bool valid() const {
      return shaderProgram != nullptr && shaderResources != nullptr;
    }
  };

  struct GpuResourceCache {
    std::unordered_map<int, VaoEntry> vaos;
    std::unordered_map<TextureCacheKey, std::shared_ptr<Texture>, TextureCacheKeyHash> textures;
    std::unordered_map<MaterialCacheKey, std::shared_ptr<MaterialRenderState>, MaterialCacheKeyHash> materials;

    void clear() {
      materials.clear();
      textures.clear();
      vaos.clear();
    }
  };

  struct SkyboxGpuCache {
    int materialId = -1;
    MaterialTexType envTexType = MaterialTexType_NONE;
    std::shared_ptr<Texture> texEnv;
    std::shared_ptr<Texture> texIrradiance;
    std::shared_ptr<Texture> texPrefilter;
    std::shared_ptr<MaterialRenderState> materialState;
    bool iblReady = false;

    void clear() {
      materialId = -1;
      envTexType = MaterialTexType_NONE;
      materialState = nullptr;
      texIrradiance = nullptr;
      texPrefilter = nullptr;
      texEnv = nullptr;
      iblReady = false;
    }
  };

 private:
  void cleanup();
  void syncAssetCaches();

  void drawShadowMap();

  void processFXAASetup();
  void processFXAADraw();

  void setupScene();
  void setupMesh(const MeshData &mesh, GpuResourceCache &cache, ShadingModel shading,
                 const std::set<UniformBlockType> &uniformBlocks);
  void setupModelNodes(const ModelNode &node, bool wireframe);
  void setupSkybox(const MeshData &skybox);

  void drawScene(bool shadowPass);
  void drawModelNodes(const ModelNode &node, bool shadowPass, const glm::mat4 &transform,
                      AlphaMode mode, float specular = 1.f);
  void drawMesh(const MeshData &mesh, GpuResourceCache &cache, ShadingModel shading,
                bool shadowPass, float specular,
                const std::function<void(RenderStates &rs)> &extraStates = nullptr);
  void drawSkybox(const MeshData &skybox);

  void setupMainBuffers();
  void setupShadowMapBuffers();
  void setupMainColorBuffer(bool multiSample);
  void setupMainDepthBuffer(bool multiSample);

  std::shared_ptr<VertexArrayObject> getOrCreateVao(const MeshData &mesh, GpuResourceCache &cache);
  std::shared_ptr<Texture> getOrCreateTexture(MaterialTexType texType, const TextureData &texData,
                                              GpuResourceCache &cache);
  std::shared_ptr<ShaderProgram> getOrCreateShaderProgram(ShadingModel shading,
                                                          const std::set<std::string> &defines);
  std::shared_ptr<PipelineStates> getOrCreatePipelineStates(const MeshData &mesh,
                                                            const std::function<void(RenderStates &rs)> &extraStates);
  std::shared_ptr<MaterialRenderState> getOrCreateMaterialState(const Material &material,
                                                                ShadingModel shading,
                                                                const std::set<UniformBlockType> &uniformBlocks,
                                                                GpuResourceCache &cache);

  void updateUniformScene();
  void updateUniformModel(const glm::mat4 &model, const glm::mat4 &view);
  void updateUniformMaterial(const Material &material, float specular = 1.f);

  bool ensureSkyboxEnvTexture(const Material &material);
  bool initSkyboxIBL();
  bool iBLEnabled() const;
  void updateIBLTextures(MaterialRenderState &matState);
  void updateShadowTextures(MaterialRenderState &matState, bool shadowPass);

  std::shared_ptr<Texture> createTextureCubeDefault(int width, int height, uint32_t usage, bool mipmaps = false);
  std::shared_ptr<Texture> createTexture2DDefault(int width, int height, TextureFormat format, uint32_t usage, bool mipmaps = false);
  bool checkMeshFrustumCull(const MeshData &mesh, const glm::mat4 &transform) const;

 protected:
  Config &config_;

  Camera &cameraMain_;
  std::shared_ptr<Camera> cameraDepth_ = nullptr;
  Camera *camera_ = nullptr;

  DemoScene *scene_ = nullptr;

  int width_ = 0;
  int height_ = 0;
  int outTexId_ = 0;

  std::shared_ptr<Renderer> renderer_ = nullptr;

  // main fbo
  std::shared_ptr<FrameBuffer> fboMain_ = nullptr;
  std::shared_ptr<Texture> texColorMain_ = nullptr;
  std::shared_ptr<Texture> texDepthMain_ = nullptr;

  // shadow map
  std::shared_ptr<FrameBuffer> fboShadow_ = nullptr;
  std::shared_ptr<Texture> texDepthShadow_ = nullptr;
  std::shared_ptr<Texture> shadowPlaceholder_ = nullptr;

  // fxaa
  std::shared_ptr<QuadFilter> fxaaFilter_ = nullptr;
  std::shared_ptr<Texture> texColorFxaa_ = nullptr;

  // ibl
  std::shared_ptr<Texture> iblPlaceholder_ = nullptr;
  std::shared_ptr<IBLGenerator> iblGenerator_ = nullptr;

  // uniforms
  std::shared_ptr<UniformBlock> uniformBlockScene_;
  std::shared_ptr<UniformBlock> uniformBlockModel_;
  std::shared_ptr<UniformBlock> uniformBlockMaterial_;

  // Viewer-owned GPU asset caches (strictly tied to renderer_ lifetime)
  int activeModelId_ = -1;
  bool cachedMipmaps_ = false;
  GpuResourceCache staticGpu_;
  GpuResourceCache modelGpu_;
  SkyboxGpuCache skyboxGpu_;

  // Shared shader & pipeline caches
  std::unordered_map<ShaderProgramCacheKey, std::shared_ptr<ShaderProgram>, ShaderProgramCacheKeyHash> programCache_;
  std::unordered_map<PipelineStatesCacheKey, std::shared_ptr<PipelineStates>, PipelineStatesCacheKeyHash> pipelineCache_;
};

}  // namespace View
}  // namespace SoftGL
