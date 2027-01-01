/*
 * SoftGLRender Unit Tests - Viewer Core (Camera, OrbitController, Material, MeshData, ModelLoader)
 */

#include <cstdint>
#include <gtest/gtest.h>

#include <cmath>
#include <cstring>

#include "TestHelpers.h"
#include "Viewer/Camera.h"
#include "Viewer/Config.h"
#include "Viewer/Material.h"
#include "Viewer/ModelLoader.h"
#include "Viewer/OrbitController.h"

namespace SoftGL {
namespace View {
namespace {

TEST(CameraTest, ProjectionNormalAndReverseZ) {
  Camera cam;
  cam.setPerspective(glm::radians(60.f), 1.5f, 0.1f, 100.f);
  cam.lookAt(glm::vec3(0.f, 0.f, 5.f), glm::vec3(0.f, 0.f, 0.f), glm::vec3(0.f, 1.f, 0.f));

  // Normal Z: near plane (-near in view space) maps to NDC z = 0, far approaches 1
  cam.setReverseZ(false);
  glm::mat4 proj = cam.projectionMatrix();
  glm::vec4 nearClip = proj * glm::vec4(0.f, 0.f, -0.1f, 1.f);
  glm::vec4 farClip = proj * glm::vec4(0.f, 0.f, -1000.f, 1.f);
  EXPECT_NEAR(nearClip.z / nearClip.w, 0.f, 1e-5f);
  EXPECT_GT(farClip.z / farClip.w, 0.99f);
  EXPECT_LE(farClip.z / farClip.w, 1.f);

  // Reverse Z: near plane maps to NDC z = 1, far approaches 0
  cam.setReverseZ(true);
  glm::mat4 projRev = cam.projectionMatrix();
  glm::vec4 nearClipRev = projRev * glm::vec4(0.f, 0.f, -0.1f, 1.f);
  glm::vec4 farClipRev = projRev * glm::vec4(0.f, 0.f, -1000.f, 1.f);
  EXPECT_NEAR(nearClipRev.z / nearClipRev.w, 1.f, 1e-5f);
  EXPECT_GE(farClipRev.z / farClipRev.w, 0.f);
  EXPECT_LT(farClipRev.z / farClipRev.w, 0.01f);
}

TEST(CameraTest, ViewMatrixAndFrustumContainment) {
  Camera cam;
  cam.setPerspective(glm::radians(60.f), 1.0f, 0.5f, 50.f);
  cam.lookAt(glm::vec3(0.f, 0.f, 5.f), glm::vec3(0.f, 0.f, 0.f), glm::vec3(0.f, 1.f, 0.f));
  cam.update();

  const Frustum &f = cam.getFrustum();
  EXPECT_TRUE(f.intersects(glm::vec3(0.f, 0.f, 0.f)));
  EXPECT_TRUE(f.intersects(BoundingBox(glm::vec3(-0.5f), glm::vec3(0.5f))));
  EXPECT_FALSE(f.intersects(glm::vec3(0.f, 0.f, 10.f)));
  EXPECT_FALSE(f.intersects(BoundingBox(glm::vec3(-1.f, -1.f, 8.f), glm::vec3(1.f, 1.f, 10.f))));
  EXPECT_FALSE(f.intersects(glm::vec3(0.f, 0.f, -100.f)));

  glm::vec4 eyeView = cam.viewMatrix() * glm::vec4(cam.eye(), 1.f);
  EXPECT_NEAR(eyeView.x, 0.f, 1e-5f);
  EXPECT_NEAR(eyeView.y, 0.f, 1e-5f);
  EXPECT_NEAR(eyeView.z, 0.f, 1e-5f);
}

TEST(OrbitControllerTest, RotatePanZoomAndReset) {
  Camera cam;
  cam.setPerspective(glm::radians(60.f), 1.0f, 0.1f, 100.f);
  OrbitController orbit(cam);
  orbit.update();

  glm::vec3 initialEye = cam.eye();
  glm::vec3 initialCenter = cam.center();

  orbit.rotateByPixels(50.0, 20.0);
  orbit.update();
  EXPECT_GT(glm::length(cam.eye() - initialEye), 0.01f);
  EXPECT_NEAR(glm::length(cam.eye() - initialCenter), glm::length(initialEye - initialCenter), 1e-4f);

  orbit.zoomByPixels(0.0, 500.0);
  orbit.update();
  EXPECT_NEAR(glm::length(cam.eye() - cam.center()), 1.0f, 1e-4f);

  orbit.panByPixels(20.0, -10.0);
  orbit.update();
  EXPECT_GT(glm::length(cam.center() - initialCenter), 1e-4f);

  orbit.reset();
  orbit.update();
  EXPECT_NEAR(glm::length(cam.eye() - initialEye), 0.f, 1e-5f);
  EXPECT_NEAR(glm::length(cam.center() - initialCenter), 0.f, 1e-5f);
}

TEST(OrbitControllerTest, SmoothOrbitDamping) {
  Camera cam;
  cam.setPerspective(glm::radians(60.f), 1.0f, 0.1f, 100.f);
  auto orbit = std::make_shared<OrbitController>(cam);
  SmoothOrbitController smooth(orbit);
  smooth.rotateX = 10.0;
  smooth.zoomY = 2.0;

  for (int i = 0; i < 60; i++) {
    smooth.update();
  }
  EXPECT_NEAR(smooth.rotateX, 0.0, 0.01);
  EXPECT_NEAR(smooth.zoomY, 0.0, 0.01);
}

TEST(MaterialTest, EnumStringsCopyUniqueIdAndReset) {
  EXPECT_STREQ(Material::shadingModelStr(Shading_PBR), "Shading_PBR");
  EXPECT_STREQ(Material::shadingModelStr(Shading_BlinnPhong), "Shading_BlinnPhong");
  EXPECT_STREQ(Material::materialTexTypeStr(MaterialTexType_ALBEDO), "MaterialTexType_ALBEDO");
  EXPECT_STREQ(Material::samplerDefine(MaterialTexType_NORMAL), "NORMAL_MAP");
  EXPECT_STREQ(Material::samplerName(MaterialTexType_SHADOWMAP), "u_shadowMap");
  EXPECT_EQ(Material::samplerDefine(MaterialTexType_NONE), nullptr);
  EXPECT_EQ(Material::samplerName(MaterialTexType_NONE), nullptr);

  Material matA;
  matA.shadingModel = Shading_PBR;
  matA.baseColor = glm::vec4(0.2f, 0.4f, 0.6f, 1.f);
  matA.textureData[MaterialTexType_ALBEDO].tag = "albedo.png";

  // Copy gets a fresh unique ID so GPU caches never conflate independent materials
  Material matB(matA);
  EXPECT_NE(matA.id, matB.id);
  EXPECT_EQ(matB.shadingModel, Shading_PBR);
  EXPECT_EQ(matB.textureData.count(MaterialTexType_ALBEDO), 1u);

  // Move preserves identity
  int origId = matB.id;
  Material matC(std::move(matB));
  EXPECT_EQ(matC.id, origId);

  matA.reset();
  EXPECT_EQ(matA.shadingModel, Shading_Unknown);
  EXPECT_TRUE(matA.textureData.empty());
}

TEST(MeshDataTest, CopySafetyAndTransientVertexArrayView) {
  MeshData meshA;
  ModelLoader::loadCubeMesh(meshA);
  ASSERT_EQ(meshA.primitiveCnt, 12u);
  ASSERT_EQ(meshA.indices.size(), 36u);

  // Copying MeshData must allocate fresh ID and point makeVertexArray() to the copy's own storage
  MeshData meshB(meshA);
  EXPECT_NE(meshA.id, meshB.id);

  VertexArray vaA = meshA.makeVertexArray();
  VertexArray vaB = meshB.makeVertexArray();
  EXPECT_EQ(vaA.vertexesBuffer, reinterpret_cast<const uint8_t *>(meshA.vertexes.data()));
  EXPECT_EQ(vaB.vertexesBuffer, reinterpret_cast<const uint8_t *>(meshB.vertexes.data()));
  EXPECT_NE(vaA.vertexesBuffer, vaB.vertexesBuffer);
  EXPECT_NE(vaA.indexBuffer, vaB.indexBuffer);

  // Reallocating vector storage must remain completely valid on next makeVertexArray()
  uint64_t verBefore = meshB.vertexVersion;
  meshB.vertexes.reserve(meshB.vertexes.capacity() * 4 + 128);
  meshB.markVertexesDirty();
  EXPECT_EQ(meshB.vertexVersion, verBefore + 1);
  VertexArray vaB2 = meshB.makeVertexArray();
  EXPECT_EQ(vaB2.vertexesBuffer, reinterpret_cast<const uint8_t *>(meshB.vertexes.data()));
}

TEST(ModelLoaderTest, BuiltinMeshesAssetLoadingAndFailureSafety) {
  Config cfg;
  ModelLoader loader(cfg);
  DemoScene &scene = loader.getScene();

  EXPECT_EQ(scene.floor.primitiveType, Primitive_TRIANGLE);
  EXPECT_EQ(scene.floor.primitiveCnt, 2u);
  EXPECT_EQ(scene.pointLight.primitiveType, Primitive_POINT);
  EXPECT_EQ(scene.worldAxis.primitiveType, Primitive_LINE);

  MeshData cube;
  ModelLoader::loadCubeMesh(cube);
  EXPECT_EQ(cube.primitiveCnt, 12u);
  EXPECT_EQ(cube.indices.size(), 36u);

  // Invalid model/skybox paths must fail cleanly WITHOUT polluting caches
  EXPECT_FALSE(loader.loadModel("nonexistent_file_12345.gltf"));
  EXPECT_EQ(loader.getScene().model, nullptr);
  // Repeating the same bad path must still return false (not hit a poisoned cache entry)
  EXPECT_FALSE(loader.loadModel("nonexistent_file_12345.gltf"));
  EXPECT_FALSE(loader.loadSkybox("nonexistent_skybox_12345.hdr"));
  EXPECT_FALSE(loader.loadSkybox("nonexistent_skybox_dir/"));

  const auto &assets = SoftGL::Test::TestAssetPaths::instance();
  if (!assets.loaded) {
    GTEST_SKIP() << "assets.json not available";
  }

  auto cubeIt = assets.models.find("Cube");
  ASSERT_NE(cubeIt, assets.models.end());
  EXPECT_TRUE(loader.loadModel(cubeIt->second));
  EXPECT_GT(loader.getModelPrimitiveCnt(), 0u);
  ASSERT_NE(loader.getScene().model, nullptr);
  EXPECT_GT(loader.getScene().model->vertexCnt, 0u);
  auto prevModel = loader.getScene().model;

  // Failed load after a valid model must preserve the active model intact
  EXPECT_FALSE(loader.loadModel("another_missing_model.obj"));
  EXPECT_EQ(loader.getScene().model, prevModel);

  // Loading multi-mesh model populates shared materials vector
  auto headIt = assets.models.find("AfricanHead");
  ASSERT_NE(headIt, assets.models.end());
  EXPECT_TRUE(loader.loadModel(headIt->second));
  EXPECT_GT(loader.getModelPrimitiveCnt(), 100u);
  EXPECT_FALSE(loader.getScene().model->materials.empty());
}

}  // namespace
}  // namespace View
}  // namespace SoftGL
