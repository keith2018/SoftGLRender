/*
 * SoftGLRender Functional Regression Tests (GoogleTest, Multi-Backend)
 */

#include <gtest/gtest.h>

#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "TestHelpers.h"
#include "Viewer/Camera.h"
#include "Viewer/Config.h"
#include "Viewer/ModelLoader.h"

namespace SoftGL {
namespace Test {
namespace {

struct FunctionalRenderResult {
  bool success = false;
  std::shared_ptr<Buffer<RGBA>> colorBuffer;
  ImageStats stats{};
};

std::unique_ptr<IOffscreenViewer> createOffscreenViewer(RendererType backend,
                                                        View::Config &cfg,
                                                        View::Camera &cam,
                                                        const std::string &shadersDir) {
  if (backend == Renderer_SOFT) {
    return std::unique_ptr<IOffscreenViewer>(new OffscreenViewerSoftware(cfg, cam));
  }
  if (backend == Renderer_OPENGL) {
    return std::unique_ptr<IOffscreenViewer>(new OffscreenViewerOpenGL(cfg, cam, shadersDir));
  }
  return std::unique_ptr<IOffscreenViewer>(new OffscreenViewerVulkan(cfg, cam, shadersDir));
}

bool isBackendAvailable(RendererType backend) {
  if (backend == Renderer_SOFT) {
    return true;
  }
  if (backend == Renderer_OPENGL) {
    return SharedHeadlessGL::ensureInitialized();
  }
  RendererVulkan probe;
  if (!probe.create()) {
    return false;
  }
  probe.destroy();
  return true;
}

FunctionalRenderResult renderScene(RendererType backend,
                                   const std::string &modelName,
                                   int width,
                                   int height,
                                   const std::function<void(View::Config &, View::Camera &)> &customize = nullptr,
                                   int frames = 1,
                                   const std::string &dumpDepthPath = "",
                                   const std::string &dumpShadowPath = "") {
  FunctionalRenderResult out;
  const auto &assets = TestAssetPaths::instance();
  if (!assets.loaded) {
    return out;
  }

  auto modelIt = assets.models.find(modelName);
  if (modelIt == assets.models.end()) {
    return out;
  }

  if (backend == Renderer_OPENGL && !SharedHeadlessGL::ensureInitialized()) {
    return out;
  }

  View::Config cfg;
  cfg.rendererType = backend;
  cfg.modelName = modelName;
  cfg.modelPath = modelIt->second;
  cfg.clearColor = glm::vec4(0.f, 0.f, 0.f, 1.f);
  cfg.ambientColor = glm::vec3(0.5f, 0.5f, 0.5f);
  cfg.pointLightColor = glm::vec3(0.5f, 0.5f, 0.5f);
  float rad = glm::radians(235.f);
  cfg.pointLightPosition = 2.f * glm::vec3(std::sin(rad), 1.2f, std::cos(rad));

  View::Camera cam;
  cam.setPerspective(glm::radians(View::CAMERA_FOV), static_cast<float>(width) / height,
                     View::CAMERA_NEAR, View::CAMERA_FAR);
  cam.lookAt(glm::vec3(-1.5f, 3.0f, 3.0f), glm::vec3(0.f, 1.f, 0.f), glm::vec3(0.f, 1.f, 0.f));

  if (customize) {
    customize(cfg, cam);
  }
  cam.setReverseZ(cfg.reverseZ);
  cam.update();

  if (cfg.showSkybox && !cfg.skyboxName.empty()) {
    auto skyIt = assets.skyboxes.find(cfg.skyboxName);
    if (skyIt != assets.skyboxes.end()) {
      cfg.skyboxPath = skyIt->second;
    }
  }

  View::ModelLoader loader(cfg);
  if (!loader.loadModel(cfg.modelPath)) {
    return out;
  }
  if (cfg.showSkybox && !cfg.skyboxPath.empty()) {
    if (!loader.loadSkybox(cfg.skyboxPath)) {
      return out;
    }
  }

  View::DemoScene &scene = loader.getScene();
  scene.pointLight.vertexes[0].a_position = cfg.pointLightPosition;
  scene.pointLight.markVertexesDirty();
  scene.pointLight.material->baseColor = glm::vec4(cfg.pointLightColor, 1.f);

  auto viewer = createOffscreenViewer(backend, cfg, cam, assets.shadersDir);
  if (!viewer || !viewer->create(width, height)) {
    return out;
  }

  for (int i = 0; i < frames; i++) {
    viewer->configRenderer();
    viewer->drawFrame(scene);
  }
  viewer->waitRenderIdle();

  out.colorBuffer = viewer->readColorBuffer();
  if (!dumpDepthPath.empty()) {
    viewer->dumpDepthBuffer(dumpDepthPath);
  }
  if (!dumpShadowPath.empty() && cfg.shadowMap) {
    viewer->dumpShadowMap(dumpShadowPath);
  }

  viewer->waitRenderIdle();
  viewer->destroy();

  if (out.colorBuffer) {
    out.stats = computeImageStats(*out.colorBuffer, clearColorToRGBA(cfg.clearColor));
    out.success = true;
  }
  return out;
}

class FunctionalRenderTest : public ::testing::TestWithParam<RendererType> {
 protected:
  void SetUp() override {
    backend_ = GetParam();
    if (!TestAssetPaths::instance().loaded) {
      GTEST_SKIP() << "assets.json not available";
    }
    if (!isBackendAvailable(backend_)) {
      GTEST_SKIP() << rendererTypeName(backend_) << " backend unavailable";
    }
  }

  RendererType backend_ = Renderer_SOFT;
  static constexpr int kW = 128;
  static constexpr int kH = 128;
};

TEST_P(FunctionalRenderTest, BlinnPhongObjAndDepthShadowDump) {
  const std::string depthTmp = "./gtest_depth_tmp.png";
  const std::string shadowTmp = "./gtest_shadow_tmp.png";
  auto res = renderScene(backend_, "AfricanHead", kW, kH, nullptr, 1, depthTmp, shadowTmp);
  ASSERT_TRUE(res.success);
  EXPECT_GT(res.stats.nonBgRatio, 0.05);
  EXPECT_GT(res.stats.lumaStdDev, 5.0);
  EXPECT_TRUE(FileUtils::exists(depthTmp));
  EXPECT_TRUE(FileUtils::exists(shadowTmp));
  std::remove(depthTmp.c_str());
  std::remove(shadowTmp.c_str());
}

TEST_P(FunctionalRenderTest, PBRGltfAndBlendAndMipmaps) {
  auto pbr = renderScene(backend_, "DamagedHelmet", kW, kH);
  ASSERT_TRUE(pbr.success);
  EXPECT_GT(pbr.stats.nonBgRatio, 0.05);
  EXPECT_GT(pbr.stats.lumaStdDev, 5.0);

  auto blend = renderScene(backend_, "GlassTable", kW, kH);
  ASSERT_TRUE(blend.success);
  EXPECT_GT(blend.stats.nonBgRatio, 0.05);
  EXPECT_GT(blend.stats.lumaStdDev, 5.0);

  auto mip = renderScene(backend_, "Brickwall", kW, kH, [](View::Config &c, View::Camera &) {
    c.mipmaps = true;
  });
  ASSERT_TRUE(mip.success);
  EXPECT_GT(mip.stats.nonBgRatio, 0.05);
}

TEST_P(FunctionalRenderTest, WireframeCoverageLessThanSolid) {
  auto solid = renderScene(backend_, "Cube", kW, kH, [](View::Config &c, View::Camera &) {
    c.showFloor = false;
    c.worldAxis = false;
    c.shadowMap = false;
  });
  auto wire = renderScene(backend_, "Cube", kW, kH, [](View::Config &c, View::Camera &) {
    c.showFloor = false;
    c.worldAxis = false;
    c.shadowMap = false;
    c.wireframe = true;
  });
  ASSERT_TRUE(solid.success && wire.success);
  EXPECT_GT(solid.stats.nonBgRatio, 0.05);
  EXPECT_GT(wire.stats.nonBgRatio, 0.005);
  EXPECT_LT(wire.stats.nonBgRatio, solid.stats.nonBgRatio);
}

TEST_P(FunctionalRenderTest, AntiAliasingMSAAAndFXAA) {
  auto base = renderScene(backend_, "DamagedHelmet", kW, kH);
  auto msaa = renderScene(backend_, "DamagedHelmet", kW, kH, [](View::Config &c, View::Camera &) {
    c.aaType = View::AAType_MSAA;
  });
  auto fxaa = renderScene(backend_, "DamagedHelmet", kW, kH, [](View::Config &c, View::Camera &) {
    c.aaType = View::AAType_FXAA;
  });
  ASSERT_TRUE(base.success && msaa.success && fxaa.success);

  auto diffMsaa = compareImages(*msaa.colorBuffer, *base.colorBuffer);
  EXPECT_TRUE(diffMsaa.sizeMatched);
  EXPECT_LT(diffMsaa.rmse, 22.0);

  auto diffFxaa = compareImages(*fxaa.colorBuffer, *base.colorBuffer);
  EXPECT_TRUE(diffFxaa.sizeMatched);
  EXPECT_LT(diffFxaa.rmse, 25.0);
}

TEST_P(FunctionalRenderTest, ReverseZMatchesNormalZ) {
  auto normal = renderScene(backend_, "DamagedHelmet", kW, kH);
  auto rev = renderScene(backend_, "DamagedHelmet", kW, kH, [](View::Config &c, View::Camera &) {
    c.reverseZ = true;
  });
  ASSERT_TRUE(normal.success && rev.success);
  auto diff = compareImages(*rev.colorBuffer, *normal.colorBuffer);
  EXPECT_TRUE(diff.sizeMatched);
  EXPECT_LT(diff.rmse, 8.0);
}

TEST_P(FunctionalRenderTest, ShadowToggleChangesOutput) {
  auto on = renderScene(backend_, "Brickwall", kW, kH, [](View::Config &c, View::Camera &) {
    c.shadowMap = true;
  });
  auto off = renderScene(backend_, "Brickwall", kW, kH, [](View::Config &c, View::Camera &) {
    c.shadowMap = false;
  });
  ASSERT_TRUE(on.success && off.success);
  auto diff = compareImages(*on.colorBuffer, *off.colorBuffer);
  EXPECT_GT(diff.diffPixels, 0u);
}

TEST_P(FunctionalRenderTest, SkyboxAndPBRIBL) {
  auto noIbl = renderScene(backend_, "DamagedHelmet", kW, kH);
  auto ibl = renderScene(backend_, "DamagedHelmet", kW, kH, [](View::Config &c, View::Camera &) {
    c.skyboxName = "Lake";
    c.showSkybox = true;
    c.pbrIbl = true;
  });
  ASSERT_TRUE(noIbl.success && ibl.success);
  EXPECT_GT(ibl.stats.nonBgRatio, 0.90);
  auto diff = compareImages(*ibl.colorBuffer, *noIbl.colorBuffer);
  EXPECT_GT(diff.diffPixels, 0u);
}

TEST_P(FunctionalRenderTest, MultiFrameStabilityAndCustomCamera) {
  auto f1 = renderScene(backend_, "Robot", kW, kH, nullptr, 1);
  auto f2 = renderScene(backend_, "Robot", kW, kH, nullptr, 2);
  ASSERT_TRUE(f1.success && f2.success);
  auto diffFrames = compareImages(*f1.colorBuffer, *f2.colorBuffer, 2);
  EXPECT_LT(diffFrames.rmse, 2.0);

  auto defCam = renderScene(backend_, "BoomBox", kW, kH);
  auto custCam = renderScene(backend_, "BoomBox", kW, kH, [](View::Config &c, View::Camera &cam) {
    cam.lookAt(glm::vec3(2.2f, 2.0f, 2.5f), glm::vec3(0.f, 1.f, 0.f), glm::vec3(0.f, 1.f, 0.f));
    c.pointLightColor = glm::vec3(0.9f, 0.8f, 0.7f);
  });
  ASSERT_TRUE(defCam.success && custCam.success);
  EXPECT_GT(compareImages(*defCam.colorBuffer, *custCam.colorBuffer).diffPixels, 0u);
}

TEST_P(FunctionalRenderTest, GpuCacheDeduplicationEvictionAndResize) {
  const auto &assets = TestAssetPaths::instance();
  View::Config cfg;
  cfg.rendererType = backend_;
  cfg.clearColor = glm::vec4(0.f, 0.f, 0.f, 1.f);
  cfg.showFloor = false;
  cfg.worldAxis = false;
  cfg.shadowMap = false;

  View::Camera cam;
  cam.setPerspective(glm::radians(View::CAMERA_FOV), 1.0f, View::CAMERA_NEAR, View::CAMERA_FAR);
  cam.lookAt(glm::vec3(0.f, 0.f, 4.f), glm::vec3(0.f, 0.f, 0.f), glm::vec3(0.f, 1.f, 0.f));
  cam.update();

  // Build synthetic model with 3 meshes sharing 1 Material & 1 TextureData
  auto sharedTexBuf = Buffer<RGBA>::makeDefault(4, 4);
  sharedTexBuf->setAll(RGBA(220, 120, 60, 255));

  auto sharedMat = std::make_shared<View::Material>();
  sharedMat->shadingModel = View::Shading_BlinnPhong;
  auto &td = sharedMat->textureData[View::MaterialTexType_ALBEDO];
  td.tag = "synthetic_shared_albedo";
  td.width = 4;
  td.height = 4;
  td.data = {sharedTexBuf};

  auto modelA = std::make_shared<View::Model>();
  modelA->materials.push_back(sharedMat);
  for (int i = 0; i < 3; i++) {
    View::MeshData m;
    View::ModelLoader::loadCubeMesh(m);
    m.material = sharedMat;
    m.aabb = BoundingBox(glm::vec3(-1.f), glm::vec3(1.f));
    modelA->rootNode.meshes.push_back(std::move(m));
  }

  // Second model with a single untextured mesh
  auto matB = std::make_shared<View::Material>();
  matB->shadingModel = View::Shading_BaseColor;
  matB->baseColor = glm::vec4(0.2f, 0.8f, 0.3f, 1.f);
  auto modelB = std::make_shared<View::Model>();
  modelB->materials.push_back(matB);
  {
    View::MeshData m;
    View::ModelLoader::loadCubeMesh(m);
    m.material = matB;
    m.aabb = BoundingBox(glm::vec3(-1.f), glm::vec3(1.f));
    modelB->rootNode.meshes.push_back(std::move(m));
  }

  View::DemoScene scene;
  scene.model = modelA;

  auto viewer = createOffscreenViewer(backend_, cfg, cam, assets.shadersDir);
  ASSERT_TRUE(viewer->create(64, 64));

  // Render Model A: 3 VAOs, but ONLY 1 deduplicated GPU texture & 1 deduplicated MaterialRenderState
  viewer->configRenderer();
  viewer->drawFrame(scene);
  auto statsA = viewer->getGpuCacheStats();
  EXPECT_EQ(statsA.modelVaoCount, 3u);
  EXPECT_EQ(statsA.modelTextureCount, 1u);
  EXPECT_EQ(statsA.modelMaterialCount, 1u);

  // Switch to Model B: Model A's GPU cache must be evicted completely
  scene.model = modelB;
  viewer->configRenderer();
  viewer->drawFrame(scene);
  auto statsB = viewer->getGpuCacheStats();
  EXPECT_EQ(statsB.modelVaoCount, 1u);
  EXPECT_EQ(statsB.modelTextureCount, 0u);
  EXPECT_EQ(statsB.modelMaterialCount, 1u);

  // Toggle FXAA on -> off: FXAA GPU resources must be freed when disabled
  cfg.aaType = View::AAType_FXAA;
  viewer->configRenderer();
  viewer->drawFrame(scene);
  EXPECT_TRUE(viewer->getGpuCacheStats().hasFxaaResources);

  cfg.aaType = View::AAType_NONE;
  viewer->configRenderer();
  viewer->drawFrame(scene);
  EXPECT_FALSE(viewer->getGpuCacheStats().hasFxaaResources);

  // Runtime resize must rebuild main targets cleanly
  viewer->resize(96, 80);
  viewer->configRenderer();
  viewer->drawFrame(scene);
  auto resizedBuf = viewer->readColorBuffer();
  ASSERT_NE(resizedBuf, nullptr);
  EXPECT_EQ(resizedBuf->getWidth(), 96u);
  EXPECT_EQ(resizedBuf->getHeight(), 80u);

  viewer->destroy();
}

TEST_P(FunctionalRenderTest, FrustumCullDoesNotSkipSiblingsOrChildren) {
  const auto &assets = TestAssetPaths::instance();
  View::Config cfg;
  cfg.rendererType = backend_;
  cfg.clearColor = glm::vec4(0.f, 0.f, 0.f, 1.f);
  cfg.showFloor = false;
  cfg.worldAxis = false;
  cfg.shadowMap = false;
  cfg.showLight = false;

  View::Camera cam;
  cam.setPerspective(glm::radians(60.f), 1.0f, 0.1f, 50.f);
  cam.lookAt(glm::vec3(0.f, 0.f, 4.f), glm::vec3(0.f, 0.f, 0.f), glm::vec3(0.f, 1.f, 0.f));
  cam.update();

  auto redMat = std::make_shared<View::Material>();
  redMat->shadingModel = View::Shading_BaseColor;
  redMat->baseColor = glm::vec4(1.f, 0.f, 0.f, 1.f);

  auto model = std::make_shared<View::Model>();
  model->materials.push_back(redMat);

  // Mesh 0 is behind camera -> culled
  View::MeshData culledMesh;
  View::ModelLoader::loadCubeMesh(culledMesh);
  culledMesh.material = redMat;
  culledMesh.aabb = BoundingBox(glm::vec3(-1.f, -1.f, 20.f), glm::vec3(1.f, 1.f, 22.f));
  model->rootNode.meshes.push_back(std::move(culledMesh));

  // Sibling Mesh 1 is right at the origin -> MUST be drawn!
  View::MeshData visibleSibling;
  View::ModelLoader::loadCubeMesh(visibleSibling);
  visibleSibling.material = redMat;
  visibleSibling.aabb = BoundingBox(glm::vec3(-1.f), glm::vec3(1.f));
  model->rootNode.meshes.push_back(std::move(visibleSibling));

  View::DemoScene scene;
  scene.model = model;

  auto viewer = createOffscreenViewer(backend_, cfg, cam, assets.shadersDir);
  ASSERT_TRUE(viewer->create(64, 64));
  viewer->configRenderer();
  viewer->drawFrame(scene);
  auto buf = viewer->readColorBuffer();
  ASSERT_NE(buf, nullptr);
  auto stats = computeImageStats(*buf, clearColorToRGBA(cfg.clearColor));
  EXPECT_GT(stats.nonBgRatio, 0.05) << "Sibling mesh after culled mesh was wrongly skipped!";
  viewer->destroy();
}

INSTANTIATE_TEST_SUITE_P(
    AllBackends,
    FunctionalRenderTest,
    ::testing::Values(Renderer_SOFT, Renderer_OPENGL, Renderer_Vulkan),
    [](const ::testing::TestParamInfo<RendererType> &info) {
      return std::string(rendererTypeName(info.param));
    });

// ---------------------------------------------------------------------------
// Cross-Backend Visual Consistency & Runtime Backend Switching
// ---------------------------------------------------------------------------

TEST(CrossBackendParityTest, DamagedHelmetConsistency) {
  if (!TestAssetPaths::instance().loaded) {
    GTEST_SKIP() << "assets.json not available";
  }

  auto soft = renderScene(Renderer_SOFT, "DamagedHelmet", 128, 128);
  ASSERT_TRUE(soft.success);

  if (isBackendAvailable(Renderer_OPENGL)) {
    auto gl = renderScene(Renderer_OPENGL, "DamagedHelmet", 128, 128);
    ASSERT_TRUE(gl.success);
    auto diff = compareImages(*soft.colorBuffer, *gl.colorBuffer);
    EXPECT_TRUE(diff.sizeMatched);
    EXPECT_LT(diff.rmse, 18.0) << "Software vs OpenGL RMSE too high: " << diff.rmse;
  }

  if (isBackendAvailable(Renderer_Vulkan)) {
    auto vk = renderScene(Renderer_Vulkan, "DamagedHelmet", 128, 128);
    ASSERT_TRUE(vk.success);
    auto diff = compareImages(*soft.colorBuffer, *vk.colorBuffer);
    EXPECT_TRUE(diff.sizeMatched);
    EXPECT_LT(diff.rmse, 18.0) << "Software vs Vulkan RMSE too high: " << diff.rmse;
  }
}

TEST(CrossBackendSwitchingTest, RuntimeSwitchAcrossAllBackendsOnSharedScene) {
  const auto &assets = TestAssetPaths::instance();
  if (!assets.loaded) {
    GTEST_SKIP() << "assets.json not available";
  }

  auto modelIt = assets.models.find("DamagedHelmet");
  auto skyIt = assets.skyboxes.find("Lake");
  ASSERT_NE(modelIt, assets.models.end());
  ASSERT_NE(skyIt, assets.skyboxes.end());

  // Single CPU ModelLoader / DemoScene shared across all runtime backend switches (zero resetStates!)
  View::Config cfg;
  cfg.clearColor = glm::vec4(0.f, 0.f, 0.f, 1.f);
  cfg.showSkybox = true;
  cfg.pbrIbl = true;
  cfg.shadowMap = true;
  cfg.showFloor = true;
  float rad = glm::radians(235.f);
  cfg.pointLightPosition = 2.f * glm::vec3(std::sin(rad), 1.2f, std::cos(rad));

  View::Camera cam;
  cam.setPerspective(glm::radians(View::CAMERA_FOV), 1.0f, View::CAMERA_NEAR, View::CAMERA_FAR);
  cam.lookAt(glm::vec3(-1.5f, 3.0f, 3.0f), glm::vec3(0.f, 1.f, 0.f), glm::vec3(0.f, 1.f, 0.f));
  cam.update();

  View::ModelLoader loader(cfg);
  ASSERT_TRUE(loader.loadModel(modelIt->second));
  ASSERT_TRUE(loader.loadSkybox(skyIt->second));
  View::DemoScene &scene = loader.getScene();
  scene.pointLight.vertexes[0].a_position = cfg.pointLightPosition;
  scene.pointLight.markVertexesDirty();

  std::vector<RendererType> available;
  for (RendererType b : {Renderer_SOFT, Renderer_OPENGL, Renderer_Vulkan}) {
    if (isBackendAvailable(b)) {
      available.push_back(b);
    }
  }
  ASSERT_FALSE(available.empty());

  // Build switching sequence visiting every available backend twice (e.g. Soft->GL->VK->Soft->VK->GL)
  std::vector<RendererType> sequence = available;
  for (auto it = available.rbegin(); it != available.rend(); ++it) {
    sequence.push_back(*it);
  }

  std::shared_ptr<Buffer<RGBA>> firstSoftImg;
  for (size_t step = 0; step < sequence.size(); step++) {
    RendererType backend = sequence[step];
    cfg.rendererType = backend;
    cfg.aaType = (step % 3 == 0) ? View::AAType_NONE
                                 : (step % 3 == 1 ? View::AAType_MSAA : View::AAType_FXAA);

    // Mutate point light position mid-flight to verify vertexVersion propagates across backends
    scene.pointLight.vertexes[0].a_position.x = cfg.pointLightPosition.x + 0.05f * static_cast<float>(step);
    scene.pointLight.markVertexesDirty();

    auto viewer = createOffscreenViewer(backend, cfg, cam, assets.shadersDir);
    ASSERT_TRUE(viewer->create(96, 96)) << "Failed creating backend " << rendererTypeName(backend);

    viewer->configRenderer();
    viewer->drawFrame(scene);
    viewer->drawFrame(scene);
    viewer->waitRenderIdle();

    auto img = viewer->readColorBuffer();
    ASSERT_NE(img, nullptr) << "Readback failed on step " << step;
    auto stats = computeImageStats(*img, clearColorToRGBA(cfg.clearColor));
    EXPECT_GT(stats.nonBgRatio, 0.90) << "Empty frame after backend switch at step " << step;
    EXPECT_TRUE(viewer->getGpuCacheStats().hasIblResources);

    if (backend == Renderer_SOFT && !firstSoftImg) {
      firstSoftImg = img;
    }

    // Rely on RAII destructor / destroy() to fully release old backend before next iteration
    viewer->destroy();
  }
}

TEST(CrossBackendSwitchingTest, SimultaneousViewersSharePureCpuScene) {
  const auto &assets = TestAssetPaths::instance();
  if (!assets.loaded) {
    GTEST_SKIP() << "assets.json not available";
  }

  auto modelIt = assets.models.find("Cube");
  ASSERT_NE(modelIt, assets.models.end());

  View::Config cfgA;
  cfgA.clearColor = glm::vec4(0.f, 0.f, 0.f, 1.f);
  cfgA.pointLightPosition = glm::vec3(-1.6f, 2.4f, -1.1f);
  View::Config cfgB = cfgA;

  View::Camera cam;
  cam.setPerspective(glm::radians(View::CAMERA_FOV), 1.0f, View::CAMERA_NEAR, View::CAMERA_FAR);
  cam.lookAt(glm::vec3(-1.5f, 3.0f, 3.0f), glm::vec3(0.f, 1.f, 0.f), glm::vec3(0.f, 1.f, 0.f));
  cam.update();

  View::ModelLoader loader(cfgA);
  ASSERT_TRUE(loader.loadModel(modelIt->second));
  View::DemoScene &scene = loader.getScene();
  scene.pointLight.vertexes[0].a_position = cfgA.pointLightPosition;
  scene.pointLight.markVertexesDirty();

  // Keep two Viewers (different backends if available) alive simultaneously on the exact same DemoScene
  auto viewerSoft = createOffscreenViewer(Renderer_SOFT, cfgA, cam, assets.shadersDir);
  ASSERT_TRUE(viewerSoft->create(128, 128));

  RendererType secondBackend = isBackendAvailable(Renderer_Vulkan)
                                   ? Renderer_Vulkan
                                   : (isBackendAvailable(Renderer_OPENGL) ? Renderer_OPENGL : Renderer_SOFT);
  auto viewerOther = createOffscreenViewer(secondBackend, cfgB, cam, assets.shadersDir);
  ASSERT_TRUE(viewerOther->create(128, 128));

  viewerSoft->configRenderer();
  viewerOther->configRenderer();
  viewerSoft->drawFrame(scene);
  viewerOther->drawFrame(scene);

  auto imgA = viewerSoft->readColorBuffer();
  auto imgB = viewerOther->readColorBuffer();
  ASSERT_NE(imgA, nullptr);
  ASSERT_NE(imgB, nullptr);

  auto diff = compareImages(*imgA, *imgB);
  EXPECT_TRUE(diff.sizeMatched);
  EXPECT_LT(diff.rmse, 18.0);

  // Destroy in arbitrary order (viewer destructors handle cleanup via RAII even without explicit destroy())
}

}  // namespace
}  // namespace Test
}  // namespace SoftGL
