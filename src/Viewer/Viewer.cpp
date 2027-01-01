/*
 * SoftGLRender
 * @author 	: keith@robot9.me
 *
 */

#include "Viewer.h"
#include <algorithm>
#include <cstdint>
#include "Base/Logger.h"

namespace SoftGL {
namespace View {

#define SHADOW_MAP_WIDTH 512
#define SHADOW_MAP_HEIGHT 512

#define CREATE_UNIFORM_BLOCK(name) renderer_->createUniformBlock(#name, sizeof(name))

Viewer::~Viewer() {
  // Base destructor guarantees cleanup even if caller forgot to call destroy()
  cleanup();
  cameraDepth_ = nullptr;
  if (renderer_) {
    renderer_->destroy();
    renderer_ = nullptr;
  }
}

bool Viewer::create(int width, int height, int outTexId) {
  cleanup();

  width_ = width;
  height_ = height;
  outTexId_ = outTexId;

  // main camera
  camera_ = &cameraMain_;

  // depth camera
  if (!cameraDepth_) {
    cameraDepth_ = std::make_shared<Camera>();
    cameraDepth_->setPerspective(glm::radians(CAMERA_FOV),
                                 static_cast<float>(SHADOW_MAP_WIDTH) / static_cast<float>(SHADOW_MAP_HEIGHT),
                                 CAMERA_NEAR, CAMERA_FAR);
  }

  // create renderer
  if (!renderer_) {
    renderer_ = createRenderer();
  }
  if (!renderer_) {
    LOGE("Viewer::create failed: createRenderer error");
    return false;
  }

  // create default resources
  uniformBlockScene_ = CREATE_UNIFORM_BLOCK(UniformsScene);
  uniformBlockModel_ = CREATE_UNIFORM_BLOCK(UniformsModel);
  uniformBlockMaterial_ = CREATE_UNIFORM_BLOCK(UniformsMaterial);

  shadowPlaceholder_ = createTexture2DDefault(1, 1, TextureFormat_FLOAT32, TextureUsage_Sampler);
  iblPlaceholder_ = createTextureCubeDefault(1, 1, TextureUsage_Sampler);

  cachedMipmaps_ = config_.mipmaps;
  return true;
}

void Viewer::resize(int width, int height) {
  if (width <= 0 || height <= 0 || (width == width_ && height == height_)) {
    return;
  }
  onBeforeRecreateMainTargets();
  width_ = width;
  height_ = height;

  fboMain_ = nullptr;
  texColorMain_ = nullptr;
  texDepthMain_ = nullptr;
  fxaaFilter_ = nullptr;
  texColorFxaa_ = nullptr;
}

void Viewer::destroy() {
  onBeforeRecreateMainTargets();
  cleanup();
  cameraDepth_ = nullptr;
  if (renderer_) {
    renderer_->destroy();
    renderer_ = nullptr;
  }
}

void Viewer::onBeforeRecreateMainTargets() {
  waitRenderIdle();
}

void Viewer::cleanup() {
  if (renderer_) {
    renderer_->waitIdle();
  }

  skyboxGpu_.clear();
  modelGpu_.clear();
  staticGpu_.clear();
  activeModelId_ = -1;

  fboMain_ = nullptr;
  texColorMain_ = nullptr;
  texDepthMain_ = nullptr;
  fboShadow_ = nullptr;
  texDepthShadow_ = nullptr;
  shadowPlaceholder_ = nullptr;
  fxaaFilter_ = nullptr;
  texColorFxaa_ = nullptr;
  iblPlaceholder_ = nullptr;
  iblGenerator_ = nullptr;
  uniformBlockScene_ = nullptr;
  uniformBlockModel_ = nullptr;
  uniformBlockMaterial_ = nullptr;
  programCache_.clear();
  pipelineCache_.clear();
}

void Viewer::resetReverseZ() {
  waitRenderIdle();
  fboShadow_ = nullptr;
  texDepthShadow_ = nullptr;
}

void Viewer::waitRenderIdle() {
  if (renderer_) {
    renderer_->waitIdle();
  }
}

ViewerGpuCacheStats Viewer::getGpuCacheStats() const {
  ViewerGpuCacheStats stats{};
  stats.modelVaoCount = modelGpu_.vaos.size();
  stats.modelTextureCount = modelGpu_.textures.size();
  stats.modelMaterialCount = modelGpu_.materials.size();
  stats.staticVaoCount = staticGpu_.vaos.size();
  stats.staticMaterialCount = staticGpu_.materials.size();
  stats.programCount = programCache_.size();
  stats.pipelineCount = pipelineCache_.size();
  stats.hasFxaaResources = (texColorFxaa_ != nullptr || fxaaFilter_ != nullptr);
  stats.hasSkyboxEnv = (skyboxGpu_.texEnv != nullptr);
  stats.hasIblResources = (skyboxGpu_.texIrradiance != nullptr && skyboxGpu_.texPrefilter != nullptr);
  return stats;
}

void Viewer::configRenderer() {
  if (renderer_ && !renderer_->caps().reverseZ) {
    config_.reverseZ = false;
  }
  if (camera_) {
    camera_->setReverseZ(config_.reverseZ);
  }
  if (cameraDepth_) {
    cameraDepth_->setReverseZ(config_.reverseZ);
  }
}

void Viewer::syncAssetCaches() {
  // Evict old model GPU cache when switching models or toggling mipmaps
  int curModelId = scene_->model ? scene_->model->id : -1;
  bool mipmapsChanged = (config_.mipmaps != cachedMipmaps_);
  if (curModelId != activeModelId_ || mipmapsChanged) {
    renderer_->waitIdle();
    modelGpu_.clear();
    if (mipmapsChanged) {
      staticGpu_.materials.clear();
      staticGpu_.textures.clear();
    }
    activeModelId_ = curModelId;
    cachedMipmaps_ = config_.mipmaps;
  }

  // Evict old skybox & IBL GPU textures when switching skyboxes
  int curSkyboxMatId = scene_->skybox.material ? scene_->skybox.material->id : -1;
  if (curSkyboxMatId != skyboxGpu_.materialId) {
    renderer_->waitIdle();
    skyboxGpu_.clear();
    skyboxGpu_.materialId = curSkyboxMatId;
  }
}

void Viewer::drawFrame(DemoScene &scene) {
  if (!renderer_) {
    return;
  }

  scene_ = &scene;
  syncAssetCaches();

  // Setup GPU resources before recording frame commands
  setupMainBuffers();
  setupShadowMapBuffers();
  initSkyboxIBL();
  setupScene();
  processFXAASetup();

  // Record & submit frame render passes
  renderer_->beginFrame();

  // Shadow pass
  drawShadowMap();

  // Main pass
  ClearStates clearStates{};
  clearStates.colorFlag = true;
  clearStates.depthFlag = config_.depthTest;
  clearStates.clearColor = config_.clearColor;
  clearStates.clearDepth = config_.reverseZ ? 0.f : 1.f;

  renderer_->beginRenderPass(fboMain_, clearStates);
  renderer_->setViewPort(0, 0, width_, height_);
  drawScene(false);
  renderer_->endRenderPass();

  // Post-process pass (FXAA)
  processFXAADraw();

  renderer_->endFrame();
}

void Viewer::drawShadowMap() {
  if (!config_.shadowMap || !fboShadow_) {
    return;
  }

  ClearStates clearDepth{};
  clearDepth.depthFlag = true;
  clearDepth.clearDepth = config_.reverseZ ? 0.f : 1.f;
  renderer_->beginRenderPass(fboShadow_, clearDepth);
  renderer_->setViewPort(0, 0, SHADOW_MAP_WIDTH, SHADOW_MAP_HEIGHT);

  cameraDepth_->lookAt(config_.pointLightPosition, glm::vec3(0), glm::vec3(0, 1, 0));
  cameraDepth_->update();
  camera_ = cameraDepth_.get();

  drawScene(true);

  renderer_->endRenderPass();
  camera_ = &cameraMain_;
}

void Viewer::processFXAASetup() {
  if (config_.aaType != AAType_FXAA) {
    // Release FXAA GPU resources promptly when FXAA is turned off
    if (texColorFxaa_ || fxaaFilter_) {
      renderer_->waitIdle();
      fxaaFilter_ = nullptr;
      texColorFxaa_ = nullptr;
    }
    return;
  }

  if (!texColorFxaa_) {
    TextureDesc texDesc{};
    texDesc.width = width_;
    texDesc.height = height_;
    texDesc.type = TextureType_2D;
    texDesc.format = TextureFormat_RGBA8;
    texDesc.usage = TextureUsage_Sampler | TextureUsage_AttachmentColor;
    texDesc.useMipmaps = false;
    texDesc.multiSample = false;
    texColorFxaa_ = renderer_->createTexture(texDesc);

    SamplerDesc sampler{};
    sampler.filterMin = Filter_LINEAR;
    sampler.filterMag = Filter_LINEAR;
    texColorFxaa_->setSamplerDesc(sampler);

    texColorFxaa_->initImageData();
  }

  if (!fxaaFilter_) {
    fxaaFilter_ = std::make_shared<QuadFilter>(width_, height_, renderer_,
                                               [&](ShaderProgram &program) -> bool {
                                                 return loadShaders(program, Shading_FXAA);
                                               });
  }

  fboMain_->setColorAttachment(texColorFxaa_, 0);
  fboMain_->setOffscreen(true);

  fxaaFilter_->setTextures(texColorFxaa_, texColorMain_);
}

void Viewer::processFXAADraw() {
  if (config_.aaType != AAType_FXAA || !fxaaFilter_) {
    return;
  }
  fxaaFilter_->draw();
}

void Viewer::setupScene() {
  if (config_.showLight && scene_->pointLight.material) {
    setupMesh(scene_->pointLight, staticGpu_, scene_->pointLight.material->shadingModel,
              {UniformBlock_Model, UniformBlock_Material});
  }

  if (config_.worldAxis && scene_->worldAxis.material) {
    setupMesh(scene_->worldAxis, staticGpu_, scene_->worldAxis.material->shadingModel,
              {UniformBlock_Model, UniformBlock_Material});
  }

  if (config_.showFloor && scene_->floor.material) {
    ShadingModel floorShading = config_.wireframe ? Shading_BaseColor : scene_->floor.material->shadingModel;
    setupMesh(scene_->floor, staticGpu_, floorShading,
              {UniformBlock_Model, UniformBlock_Scene, UniformBlock_Material});
  }

  if (config_.showSkybox && scene_->skybox.material) {
    setupSkybox(scene_->skybox);
  }

  if (scene_->model) {
    setupModelNodes(scene_->model->rootNode, config_.wireframe);
  }
}

void Viewer::setupMesh(const MeshData &mesh, GpuResourceCache &cache, ShadingModel shading,
                       const std::set<UniformBlockType> &uniformBlocks) {
  if (!mesh.material) {
    return;
  }
  getOrCreateVao(mesh, cache);
  getOrCreateMaterialState(*mesh.material, shading, uniformBlocks, cache);
}

void Viewer::setupModelNodes(const ModelNode &node, bool wireframe) {
  for (const auto &mesh : node.meshes) {
    if (!mesh.material) {
      continue;
    }
    ShadingModel shading = wireframe ? Shading_BaseColor : mesh.material->shadingModel;
    setupMesh(mesh, modelGpu_, shading,
              {UniformBlock_Model, UniformBlock_Scene, UniformBlock_Material});
  }

  for (const auto &childNode : node.children) {
    setupModelNodes(childNode, wireframe);
  }
}

void Viewer::setupSkybox(const MeshData &skybox) {
  if (!skybox.material) {
    return;
  }
  getOrCreateVao(skybox, staticGpu_);
  if (!ensureSkyboxEnvTexture(*skybox.material)) {
    return;
  }

  if (!skyboxGpu_.materialState) {
    auto state = std::make_shared<MaterialRenderState>();
    state->shadingModel = skybox.material->shadingModel;

    std::set<std::string> defines;
    if (const char *def = Material::samplerDefine(skyboxGpu_.envTexType)) {
      defines.insert(def);
    }

    auto program = getOrCreateShaderProgram(state->shadingModel, defines);
    if (!program) {
      return;
    }
    state->shaderProgram = program;
    state->shaderResources = std::make_shared<ShaderResources>();

    const char *samplerName = Material::samplerName(skyboxGpu_.envTexType);
    if (samplerName && skyboxGpu_.texEnv) {
      auto uniform = renderer_->createUniformSampler(samplerName, *skyboxGpu_.texEnv);
      uniform->setTexture(skyboxGpu_.texEnv);
      state->shaderResources->samplers[skyboxGpu_.envTexType] = std::move(uniform);
    }
    state->shaderResources->blocks[UniformBlock_Model] = uniformBlockModel_;

    skyboxGpu_.materialState = std::move(state);
  }
}

void Viewer::drawScene(bool shadowPass) {
  updateUniformScene();
  updateUniformModel(glm::mat4(1.0f), camera_->viewMatrix());

  // Point light
  if (!shadowPass && config_.showLight && scene_->pointLight.material) {
    drawMesh(scene_->pointLight, staticGpu_, scene_->pointLight.material->shadingModel, false, 1.f);
  }

  // World axis
  if (!shadowPass && config_.worldAxis && scene_->worldAxis.material) {
    drawMesh(scene_->worldAxis, staticGpu_, scene_->worldAxis.material->shadingModel, false, 1.f);
  }

  // Floor
  if (!shadowPass && config_.showFloor && scene_->floor.material) {
    ShadingModel floorShading = config_.wireframe ? Shading_BaseColor : scene_->floor.material->shadingModel;
    drawMesh(scene_->floor, staticGpu_, floorShading, shadowPass, 0.f,
             config_.wireframe ? std::function<void(RenderStates &)>([](RenderStates &rs) {
               rs.polygonMode = PolygonMode_LINE;
             })
                               : nullptr);
  }

  // Model opaque meshes
  if (scene_->model) {
    drawModelNodes(scene_->model->rootNode, shadowPass, scene_->model->centeredTransform, Alpha_Opaque);
  }

  // Skybox
  if (!shadowPass && config_.showSkybox && scene_->skybox.material) {
    updateUniformModel(glm::mat4(1.0f), glm::mat3(camera_->viewMatrix()));
    drawSkybox(scene_->skybox);
  }

  // Model transparent meshes
  if (scene_->model) {
    drawModelNodes(scene_->model->rootNode, shadowPass, scene_->model->centeredTransform, Alpha_Blend);
  }
}

void Viewer::drawModelNodes(const ModelNode &node, bool shadowPass, const glm::mat4 &transform,
                            AlphaMode mode, float specular) {
  glm::mat4 modelMatrix = transform * node.transform;
  updateUniformModel(modelMatrix, camera_->viewMatrix());

  auto wireStateFn = config_.wireframe ? std::function<void(RenderStates &)>([](RenderStates &rs) {
    rs.polygonMode = PolygonMode_LINE;
  })
                                       : nullptr;

  for (const auto &mesh : node.meshes) {
    if (!mesh.material || mesh.material->alphaMode != mode) {
      continue;
    }

    // Frustum cull this mesh only (must continue, never return and skip siblings/children!)
    if (!checkMeshFrustumCull(mesh, modelMatrix)) {
      continue;
    }

    ShadingModel shading = config_.wireframe ? Shading_BaseColor : mesh.material->shadingModel;
    drawMesh(mesh, modelGpu_, shading, shadowPass, specular, wireStateFn);
  }

  for (const auto &childNode : node.children) {
    drawModelNodes(childNode, shadowPass, modelMatrix, mode, specular);
  }
}

void Viewer::drawMesh(const MeshData &mesh, GpuResourceCache &cache, ShadingModel shading,
                      bool shadowPass, float specular,
                      const std::function<void(RenderStates &rs)> &extraStates) {
  if (!mesh.material) {
    return;
  }

  auto vaoIt = cache.vaos.find(mesh.id);
  auto matIt = cache.materials.find({mesh.material->id, shading});
  if (vaoIt == cache.vaos.end() || matIt == cache.materials.end() || !matIt->second || !matIt->second->valid()) {
    return;
  }

  auto &matState = *matIt->second;
  updateUniformMaterial(*mesh.material, specular);

  if (shading == Shading_PBR) {
    updateIBLTextures(matState);
  }
  if (shading != Shading_Skybox && shading != Shading_BaseColor) {
    updateShadowTextures(matState, shadowPass || !config_.shadowMap);
  }

  auto pipelineStates = getOrCreatePipelineStates(mesh, extraStates);
  renderer_->setVertexArrayObject(vaoIt->second.vao);
  renderer_->setShaderProgram(matState.shaderProgram);
  renderer_->setShaderResources(matState.shaderResources);
  renderer_->setPipelineStates(pipelineStates);
  renderer_->draw();
}

void Viewer::drawSkybox(const MeshData &skybox) {
  if (!skyboxGpu_.materialState || !skyboxGpu_.materialState->valid()) {
    return;
  }
  auto vaoIt = staticGpu_.vaos.find(skybox.id);
  if (vaoIt == staticGpu_.vaos.end()) {
    return;
  }

  auto pipelineStates = getOrCreatePipelineStates(skybox, [&](RenderStates &rs) {
    rs.depthFunc = config_.reverseZ ? DepthFunc_GEQUAL : DepthFunc_LEQUAL;
    rs.depthMask = false;
  });

  renderer_->setVertexArrayObject(vaoIt->second.vao);
  renderer_->setShaderProgram(skyboxGpu_.materialState->shaderProgram);
  renderer_->setShaderResources(skyboxGpu_.materialState->shaderResources);
  renderer_->setPipelineStates(pipelineStates);
  renderer_->draw();
}

void Viewer::setupMainBuffers() {
  bool multiSample = (config_.aaType == AAType_MSAA);
  setupMainColorBuffer(multiSample);
  setupMainDepthBuffer(multiSample);

  if (!fboMain_) {
    fboMain_ = renderer_->createFrameBuffer(false);
  }
  fboMain_->setColorAttachment(texColorMain_, 0);
  fboMain_->setDepthAttachment(texDepthMain_);
  fboMain_->setOffscreen(false);

  if (!fboMain_->isValid()) {
    LOGE("setupMainBuffers failed");
  }
}

void Viewer::setupShadowMapBuffers() {
  if (!config_.shadowMap) {
    return;
  }

  if (!fboShadow_) {
    fboShadow_ = renderer_->createFrameBuffer(true);
  }

  if (!texDepthShadow_) {
    TextureDesc texDesc{};
    texDesc.width = SHADOW_MAP_WIDTH;
    texDesc.height = SHADOW_MAP_HEIGHT;
    texDesc.type = TextureType_2D;
    texDesc.format = TextureFormat_FLOAT32;
    texDesc.usage = TextureUsage_Sampler | TextureUsage_AttachmentDepth;
    texDesc.useMipmaps = false;
    texDesc.multiSample = false;
    texDepthShadow_ = renderer_->createTexture(texDesc);

    SamplerDesc sampler{};
    sampler.filterMin = Filter_NEAREST;
    sampler.filterMag = Filter_NEAREST;
    sampler.wrapS = Wrap_CLAMP_TO_BORDER;
    sampler.wrapT = Wrap_CLAMP_TO_BORDER;
    sampler.borderColor = config_.reverseZ ? Border_BLACK : Border_WHITE;
    texDepthShadow_->setSamplerDesc(sampler);

    texDepthShadow_->initImageData();
    fboShadow_->setDepthAttachment(texDepthShadow_);

    if (!fboShadow_->isValid()) {
      LOGE("setupShadowMapBuffers failed");
    }
  }
}

void Viewer::setupMainColorBuffer(bool multiSample) {
  if (!texColorMain_ || texColorMain_->multiSample != multiSample ||
      texColorMain_->width != width_ || texColorMain_->height != height_) {
    if (texColorMain_) {
      onBeforeRecreateMainTargets();
    }
    TextureDesc texDesc{};
    texDesc.width = width_;
    texDesc.height = height_;
    texDesc.type = TextureType_2D;
    texDesc.format = TextureFormat_RGBA8;
    texDesc.usage = TextureUsage_AttachmentColor | TextureUsage_RendererOutput;
    texDesc.useMipmaps = false;
    texDesc.multiSample = multiSample;
    texColorMain_ = renderer_->createTexture(texDesc);

    SamplerDesc sampler{};
    sampler.filterMin = Filter_LINEAR;
    sampler.filterMag = Filter_LINEAR;
    texColorMain_->setSamplerDesc(sampler);

    texColorMain_->initImageData();
  }
}

void Viewer::setupMainDepthBuffer(bool multiSample) {
  if (!texDepthMain_ || texDepthMain_->multiSample != multiSample ||
      texDepthMain_->width != width_ || texDepthMain_->height != height_) {
    if (texDepthMain_) {
      waitRenderIdle();
    }
    TextureDesc texDesc{};
    texDesc.width = width_;
    texDesc.height = height_;
    texDesc.type = TextureType_2D;
    texDesc.format = TextureFormat_FLOAT32;
    texDesc.usage = TextureUsage_AttachmentDepth;
    texDesc.useMipmaps = false;
    texDesc.multiSample = multiSample;
    texDepthMain_ = renderer_->createTexture(texDesc);

    SamplerDesc sampler{};
    sampler.filterMin = Filter_NEAREST;
    sampler.filterMag = Filter_NEAREST;
    texDepthMain_->setSamplerDesc(sampler);

    texDepthMain_->initImageData();
  }
}

std::shared_ptr<VertexArrayObject> Viewer::getOrCreateVao(const MeshData &mesh, GpuResourceCache &cache) {
  auto it = cache.vaos.find(mesh.id);
  if (it != cache.vaos.end()) {
    if (it->second.version != mesh.vertexVersion) {
      VertexArray va = mesh.makeVertexArray();
      it->second.vao->updateVertexData(va.vertexesBuffer, va.vertexesBufferLength);
      it->second.version = mesh.vertexVersion;
    }
    return it->second.vao;
  }

  VertexArray va = mesh.makeVertexArray();
  VaoEntry entry{};
  entry.vao = renderer_->createVertexArrayObject(va);
  entry.version = mesh.vertexVersion;
  cache.vaos[mesh.id] = entry;
  return entry.vao;
}

std::shared_ptr<Texture> Viewer::getOrCreateTexture(MaterialTexType texType,
                                                    const TextureData &texData,
                                                    GpuResourceCache &cache) {
  TextureType gpuTexType = (texType == MaterialTexType_CUBE) ? TextureType_CUBE : TextureType_2D;
  bool useMipmaps = (gpuTexType == TextureType_2D) && config_.mipmaps;

  TextureCacheKey key{};
  if (!texData.tag.empty()) {
    key.tag = texData.tag;
  } else {
    uintptr_t ptrId = texData.data.empty() ? 0 : reinterpret_cast<uintptr_t>(texData.data[0].get());
    key.tag = "__mem_" + std::to_string(ptrId);
  }
  key.type = gpuTexType;
  key.wrapS = texData.wrapModeU;
  key.wrapT = texData.wrapModeV;
  key.wrapR = (gpuTexType == TextureType_CUBE) ? texData.wrapModeW : Wrap_CLAMP_TO_EDGE;
  key.mipmaps = useMipmaps;

  auto it = cache.textures.find(key);
  if (it != cache.textures.end()) {
    return it->second;
  }

  TextureDesc texDesc{};
  texDesc.width = static_cast<int>(texData.width);
  texDesc.height = static_cast<int>(texData.height);
  texDesc.type = gpuTexType;
  texDesc.format = TextureFormat_RGBA8;
  texDesc.usage = TextureUsage_Sampler | TextureUsage_UploadData;
  texDesc.useMipmaps = useMipmaps;
  texDesc.multiSample = false;

  SamplerDesc sampler{};
  sampler.wrapS = key.wrapS;
  sampler.wrapT = key.wrapT;
  sampler.wrapR = key.wrapR;
  sampler.filterMin = useMipmaps ? Filter_LINEAR_MIPMAP_LINEAR : Filter_LINEAR;
  sampler.filterMag = Filter_LINEAR;

  auto texture = renderer_->createTexture(texDesc);
  if (!texture) {
    return nullptr;
  }
  texture->setSamplerDesc(sampler);
  texture->setImageData(texData.data);
  texture->tag = texData.tag;

  cache.textures[key] = texture;
  return texture;
}

std::shared_ptr<ShaderProgram> Viewer::getOrCreateShaderProgram(ShadingModel shading,
                                                                const std::set<std::string> &defines) {
  ShaderProgramCacheKey key{shading, defines};
  auto it = programCache_.find(key);
  if (it != programCache_.end()) {
    return it->second;
  }

  auto program = renderer_->createShaderProgram();
  program->addDefines(defines);
  if (!loadShaders(*program, shading)) {
    LOGE("getOrCreateShaderProgram failed: %s", Material::shadingModelStr(shading));
    return nullptr;
  }
  programCache_[key] = program;
  return program;
}

std::shared_ptr<PipelineStates> Viewer::getOrCreatePipelineStates(
    const MeshData &mesh,
    const std::function<void(RenderStates &rs)> &extraStates) {
  const auto &material = *mesh.material;
  RenderStates rs;
  rs.blend = (material.alphaMode == Alpha_Blend);
  rs.blendParams.SetBlendFactor(BlendFactor_SRC_ALPHA, BlendFactor_ONE_MINUS_SRC_ALPHA);

  rs.depthTest = config_.depthTest;
  rs.depthMask = !rs.blend;
  rs.depthFunc = config_.reverseZ ? DepthFunc_GREATER : DepthFunc_LESS;

  rs.cullFace = config_.cullFace && (!material.doubleSided);
  rs.primitiveType = mesh.primitiveType;
  rs.polygonMode = PolygonMode_FILL;
  rs.lineWidth = material.lineWidth;

  if (extraStates) {
    extraStates(rs);
  }

  PipelineStatesCacheKey key{rs};
  auto it = pipelineCache_.find(key);
  if (it != pipelineCache_.end()) {
    return it->second;
  }

  auto pipelineStates = renderer_->createPipelineStates(rs);
  pipelineCache_[key] = pipelineStates;
  return pipelineStates;
}

std::shared_ptr<Viewer::MaterialRenderState> Viewer::getOrCreateMaterialState(
    const Material &material,
    ShadingModel shading,
    const std::set<UniformBlockType> &uniformBlocks,
    GpuResourceCache &cache) {
  MaterialCacheKey key{material.id, shading};
  auto it = cache.materials.find(key);
  if (it != cache.materials.end()) {
    return it->second;
  }

  // Upload or reuse deduplicated GPU textures for this material
  std::map<MaterialTexType, std::shared_ptr<Texture>> boundTextures;
  for (const auto &kv : material.textureData) {
    if (kv.first == MaterialTexType_IBL_IRRADIANCE || kv.first == MaterialTexType_IBL_PREFILTER) {
      continue;
    }
    auto tex = getOrCreateTexture(kv.first, kv.second, cache);
    if (tex) {
      boundTextures[kv.first] = std::move(tex);
    }
  }

  if (shading != Shading_Skybox && shading != Shading_BaseColor) {
    boundTextures[MaterialTexType_SHADOWMAP] = shadowPlaceholder_;
  }
  if (shading == Shading_PBR) {
    boundTextures[MaterialTexType_IBL_IRRADIANCE] = iblPlaceholder_;
    boundTextures[MaterialTexType_IBL_PREFILTER] = iblPlaceholder_;
  }

  // Compute shader defines from active texture slots
  std::set<std::string> shaderDefines;
  for (const auto &kv : boundTextures) {
    if (const char *def = Material::samplerDefine(kv.first)) {
      shaderDefines.insert(def);
    }
  }

  auto program = getOrCreateShaderProgram(shading, shaderDefines);
  if (!program) {
    return nullptr;
  }

  auto state = std::make_shared<MaterialRenderState>();
  state->shadingModel = shading;
  state->shaderProgram = std::move(program);
  state->shaderResources = std::make_shared<ShaderResources>();

  // Bind texture samplers
  for (const auto &kv : boundTextures) {
    const char *samplerName = Material::samplerName(kv.first);
    if (samplerName && kv.second) {
      auto uniform = renderer_->createUniformSampler(samplerName, *kv.second);
      uniform->setTexture(kv.second);
      state->shaderResources->samplers[kv.first] = std::move(uniform);
    }
  }

  // Bind uniform blocks
  for (UniformBlockType blockType : uniformBlocks) {
    std::shared_ptr<UniformBlock> uniform = nullptr;
    switch (blockType) {
      case UniformBlock_Scene:
        uniform = uniformBlockScene_;
        break;
      case UniformBlock_Model:
        uniform = uniformBlockModel_;
        break;
      case UniformBlock_Material:
        uniform = uniformBlockMaterial_;
        break;
      default:
        break;
    }
    if (uniform) {
      state->shaderResources->blocks[blockType] = std::move(uniform);
    }
  }

  cache.materials[key] = state;
  return state;
}

void Viewer::updateUniformScene() {
  UniformsScene uniformsScene{};
  uniformsScene.u_ambientColor = config_.ambientColor;
  uniformsScene.u_cameraPosition = camera_->eye();
  uniformsScene.u_pointLightPosition = config_.pointLightPosition;
  uniformsScene.u_pointLightColor = config_.pointLightColor;
  uniformBlockScene_->setData(&uniformsScene, sizeof(UniformsScene));
}

void Viewer::updateUniformModel(const glm::mat4 &model, const glm::mat4 &view) {
  UniformsModel uniformsModel{};
  uniformsModel.u_reverseZ = config_.reverseZ ? 1u : 0u;
  uniformsModel.u_modelMatrix = model;
  uniformsModel.u_modelViewProjectionMatrix = camera_->projectionMatrix() * view * model;
  uniformsModel.u_inverseTransposeModelMatrix = glm::mat3(glm::transpose(glm::inverse(model)));

  if (config_.shadowMap && cameraDepth_) {
    const glm::mat4 biasMat = glm::mat4(0.5f, 0.0f, 0.0f, 0.0f,
                                        0.0f, 0.5f, 0.0f, 0.0f,
                                        0.0f, 0.0f, 1.0f, 0.0f,
                                        0.5f, 0.5f, 0.0f, 1.0f);
    uniformsModel.u_shadowMVPMatrix = biasMat * cameraDepth_->projectionMatrix() * cameraDepth_->viewMatrix() * model;
  }

  uniformBlockModel_->setData(&uniformsModel, sizeof(UniformsModel));
}

void Viewer::updateUniformMaterial(const Material &material, float specular) {
  UniformsMaterial uniformsMaterial{};
  uniformsMaterial.u_enableLight = config_.showLight ? 1u : 0u;
  uniformsMaterial.u_enableIBL = iBLEnabled() ? 1u : 0u;
  uniformsMaterial.u_enableShadow = config_.shadowMap ? 1u : 0u;
  uniformsMaterial.u_pointSize = material.pointSize;
  uniformsMaterial.u_kSpecular = specular;
  uniformsMaterial.u_baseColor = material.baseColor;
  uniformBlockMaterial_->setData(&uniformsMaterial, sizeof(UniformsMaterial));
}

bool Viewer::ensureSkyboxEnvTexture(const Material &material) {
  if (skyboxGpu_.texEnv) {
    return true;
  }

  auto cubeIt = material.textureData.find(MaterialTexType_CUBE);
  if (cubeIt != material.textureData.end()) {
    const auto &texData = cubeIt->second;
    TextureDesc desc{};
    desc.width = static_cast<int>(texData.width);
    desc.height = static_cast<int>(texData.height);
    desc.type = TextureType_CUBE;
    desc.format = TextureFormat_RGBA8;
    desc.usage = TextureUsage_Sampler | TextureUsage_UploadData;

    SamplerDesc sampler{};
    sampler.wrapS = texData.wrapModeU;
    sampler.wrapT = texData.wrapModeV;
    sampler.wrapR = texData.wrapModeW;
    sampler.filterMin = Filter_LINEAR;
    sampler.filterMag = Filter_LINEAR;

    auto tex = renderer_->createTexture(desc);
    if (!tex) {
      return false;
    }
    tex->setSamplerDesc(sampler);
    tex->setImageData(texData.data);
    tex->tag = texData.tag;

    skyboxGpu_.texEnv = std::move(tex);
    skyboxGpu_.envTexType = MaterialTexType_CUBE;
    return true;
  }

  auto eqIt = material.textureData.find(MaterialTexType_EQUIRECTANGULAR);
  if (eqIt != material.textureData.end()) {
    const auto &texData = eqIt->second;
    TextureDesc desc{};
    desc.width = static_cast<int>(texData.width);
    desc.height = static_cast<int>(texData.height);
    desc.type = TextureType_2D;
    desc.format = TextureFormat_RGBA8;
    desc.usage = TextureUsage_Sampler | TextureUsage_UploadData;

    SamplerDesc sampler{};
    sampler.wrapS = texData.wrapModeU;
    sampler.wrapT = texData.wrapModeV;
    sampler.filterMin = Filter_LINEAR;
    sampler.filterMag = Filter_LINEAR;

    auto tex = renderer_->createTexture(desc);
    if (!tex) {
      return false;
    }
    tex->setSamplerDesc(sampler);
    tex->setImageData(texData.data);
    tex->tag = texData.tag;

    skyboxGpu_.texEnv = std::move(tex);
    skyboxGpu_.envTexType = MaterialTexType_EQUIRECTANGULAR;
    return true;
  }

  return false;
}

bool Viewer::initSkyboxIBL() {
  if (!(config_.showSkybox && config_.pbrIbl) || !scene_->skybox.material) {
    return false;
  }

  if (skyboxGpu_.iblReady) {
    return true;
  }

  if (!iblGenerator_) {
    iblGenerator_ = std::make_shared<IBLGenerator>(renderer_);
  }

  // Always wait idle and release temporary IBL generator contexts on exit (success or failure)
  struct IblScopeGuard {
    Renderer *renderer;
    IBLGenerator *gen;
    ~IblScopeGuard() {
      if (renderer) renderer->waitIdle();
      if (gen) gen->clearCaches();
    }
  } guard{renderer_.get(), iblGenerator_.get()};

  if (!ensureSkyboxEnvTexture(*scene_->skybox.material)) {
    LOGE("initSkyboxIBL failed: skybox environment texture not available");
    return false;
  }

  std::shared_ptr<Texture> oldEqTex;  // kept alive until waitIdle() in guard
  if (skyboxGpu_.envTexType == MaterialTexType_EQUIRECTANGULAR) {
    auto tex2d = skyboxGpu_.texEnv;
    int cubeSize = std::min(tex2d->width, tex2d->height);
    auto texCvt = createTextureCubeDefault(cubeSize, cubeSize, TextureUsage_AttachmentColor | TextureUsage_Sampler);
    bool success = iblGenerator_->convertEquirectangular(
        [&](ShaderProgram &program) -> bool { return loadShaders(program, Shading_Skybox); },
        tex2d,
        texCvt);
    LOGD("convert equirectangular to cube map: %s.", success ? "success" : "failed");
    if (!success) {
      return false;
    }
    oldEqTex = skyboxGpu_.texEnv;
    skyboxGpu_.texEnv = std::move(texCvt);
    skyboxGpu_.envTexType = MaterialTexType_CUBE;
    skyboxGpu_.materialState = nullptr;  // rebuild skybox shader state for CUBE_MAP
  }

  auto textureCube = skyboxGpu_.texEnv;
  if (!textureCube) {
    LOGE("initSkyboxIBL failed: skybox texture cube not available");
    return false;
  }

  // Generate irradiance map
  LOGD("generate ibl irradiance map ...");
  auto texIrradiance = createTextureCubeDefault(kIrradianceMapSize, kIrradianceMapSize,
                                                TextureUsage_AttachmentColor | TextureUsage_Sampler);
  if (!iblGenerator_->generateIrradianceMap(
          [&](ShaderProgram &program) -> bool { return loadShaders(program, Shading_IBL_Irradiance); },
          textureCube,
          texIrradiance)) {
    LOGE("initSkyboxIBL failed: generate irradiance map failed");
    return false;
  }
  LOGD("generate ibl irradiance map done.");

  // Generate prefilter map
  LOGD("generate ibl prefilter map ...");
  auto texPrefilter = createTextureCubeDefault(kPrefilterMapSize, kPrefilterMapSize,
                                               TextureUsage_AttachmentColor | TextureUsage_Sampler, true);
  if (!iblGenerator_->generatePrefilterMap(
          [&](ShaderProgram &program) -> bool { return loadShaders(program, Shading_IBL_Prefilter); },
          textureCube,
          texPrefilter)) {
    LOGE("initSkyboxIBL failed: generate prefilter map failed");
    return false;
  }
  LOGD("generate ibl prefilter map done.");

  skyboxGpu_.texIrradiance = std::move(texIrradiance);
  skyboxGpu_.texPrefilter = std::move(texPrefilter);
  skyboxGpu_.iblReady = true;
  return true;
}

bool Viewer::iBLEnabled() const {
  return config_.showSkybox && config_.pbrIbl && skyboxGpu_.iblReady;
}

void Viewer::updateIBLTextures(MaterialRenderState &matState) {
  if (!matState.shaderResources) {
    return;
  }
  auto &samplers = matState.shaderResources->samplers;
  auto irrIt = samplers.find(MaterialTexType_IBL_IRRADIANCE);
  auto preIt = samplers.find(MaterialTexType_IBL_PREFILTER);
  if (irrIt == samplers.end() || preIt == samplers.end()) {
    return;
  }

  if (iBLEnabled() && skyboxGpu_.texIrradiance && skyboxGpu_.texPrefilter) {
    irrIt->second->setTexture(skyboxGpu_.texIrradiance);
    preIt->second->setTexture(skyboxGpu_.texPrefilter);
  } else {
    irrIt->second->setTexture(iblPlaceholder_);
    preIt->second->setTexture(iblPlaceholder_);
  }
}

void Viewer::updateShadowTextures(MaterialRenderState &matState, bool shadowPass) {
  if (!matState.shaderResources) {
    return;
  }
  auto &samplers = matState.shaderResources->samplers;
  auto it = samplers.find(MaterialTexType_SHADOWMAP);
  if (it == samplers.end()) {
    return;
  }
  if (shadowPass || !texDepthShadow_) {
    it->second->setTexture(shadowPlaceholder_);
  } else {
    it->second->setTexture(texDepthShadow_);
  }
}

std::shared_ptr<Texture> Viewer::createTextureCubeDefault(int width, int height, uint32_t usage, bool mipmaps) {
  TextureDesc texDesc{};
  texDesc.width = width;
  texDesc.height = height;
  texDesc.type = TextureType_CUBE;
  texDesc.format = TextureFormat_RGBA8;
  texDesc.usage = usage;
  texDesc.useMipmaps = mipmaps;
  texDesc.multiSample = false;
  auto textureCube = renderer_->createTexture(texDesc);
  if (!textureCube) {
    return nullptr;
  }

  SamplerDesc sampler{};
  sampler.filterMin = mipmaps ? Filter_LINEAR_MIPMAP_LINEAR : Filter_LINEAR;
  sampler.filterMag = Filter_LINEAR;
  textureCube->setSamplerDesc(sampler);

  textureCube->initImageData();
  return textureCube;
}

std::shared_ptr<Texture> Viewer::createTexture2DDefault(int width, int height, TextureFormat format,
                                                        uint32_t usage, bool mipmaps) {
  TextureDesc texDesc{};
  texDesc.width = width;
  texDesc.height = height;
  texDesc.type = TextureType_2D;
  texDesc.format = format;
  texDesc.usage = usage;
  texDesc.useMipmaps = mipmaps;
  texDesc.multiSample = false;
  auto texture2d = renderer_->createTexture(texDesc);
  if (!texture2d) {
    return nullptr;
  }

  SamplerDesc sampler{};
  sampler.filterMin = mipmaps ? Filter_LINEAR_MIPMAP_LINEAR : Filter_LINEAR;
  sampler.filterMag = Filter_LINEAR;
  texture2d->setSamplerDesc(sampler);

  texture2d->initImageData();
  return texture2d;
}

bool Viewer::checkMeshFrustumCull(const MeshData &mesh, const glm::mat4 &transform) const {
  BoundingBox bbox = mesh.aabb.transform(transform);
  return camera_->getFrustum().intersects(bbox);
}

}  // namespace View
}  // namespace SoftGL
