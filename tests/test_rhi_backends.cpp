/*
 * SoftGLRender Unit Tests - Cross-Backend RHI Contract (Software / OpenGL / Vulkan)
 */

#include <gtest/gtest.h>

#include <cmath>
#include <cstring>
#include <memory>
#include <vector>

#include "Render/OpenGL/GLSLUtils.h"
#include "Render/OpenGL/RendererOpenGL.h"
#include "Render/OpenGL/ShaderProgramOpenGL.h"
#include "Render/Software/RendererSoft.h"
#include "Render/Software/ShaderProgramSoft.h"
#include "Render/Vulkan/RendererVulkan.h"
#include "Render/Vulkan/ShaderProgramVulkan.h"
#include "TestHelpers.h"
#include "Viewer/Material.h"
#include "Viewer/Model.h"
#include "Viewer/Shader/Software/BasicSoft.h"

namespace SoftGL {
namespace {

class RHIBackendTest : public ::testing::TestWithParam<RendererType> {
 protected:
  void SetUp() override {
    backend_ = GetParam();
    if (backend_ == Renderer_OPENGL) {
      if (!SoftGL::Test::SharedHeadlessGL::ensureInitialized()) {
        GTEST_SKIP() << "Headless OpenGL context unavailable";
      }
      renderer_ = std::make_shared<RendererOpenGL>();
    } else if (backend_ == Renderer_Vulkan) {
      renderer_ = std::make_shared<RendererVulkan>();
    } else {
      renderer_ = std::make_shared<RendererSoft>();
    }

    if (!renderer_->create()) {
      renderer_.reset();
      GTEST_SKIP() << "Renderer backend unavailable: " << SoftGL::Test::rendererTypeName(backend_);
    }
  }

  void TearDown() override {
    if (renderer_) {
      renderer_->waitIdle();
      renderer_->destroy();
      renderer_.reset();
    }
  }

  std::shared_ptr<ShaderProgram> createBasicShader() {
    auto prog = renderer_->createShaderProgram();
    if (backend_ == Renderer_SOFT) {
      auto *soft = dynamic_cast<ShaderProgramSoft *>(prog.get());
      EXPECT_TRUE(soft->SetShaders(std::make_shared<ShaderBasic::VS>(), std::make_shared<ShaderBasic::FS>()));
    } else {
      const auto &assets = SoftGL::Test::TestAssetPaths::instance();
      if (assets.shadersDir.empty()) {
        return nullptr;
      }
      std::string vs = assets.shadersDir + "BasicGLSL.vert";
      std::string fs = assets.shadersDir + "BasicGLSL.frag";
      if (backend_ == Renderer_OPENGL) {
        auto *gl = dynamic_cast<ShaderProgramOpenGL *>(prog.get());
        EXPECT_TRUE(gl->compileAndLinkFile(vs, fs));
      } else {
        auto *vk = dynamic_cast<ShaderProgramVulkan *>(prog.get());
        EXPECT_TRUE(vk->compileAndLinkFile(vs, fs));
      }
    }
    return prog;
  }

  std::shared_ptr<VertexArrayObject> createFullscreenQuadVAO(float z = 0.5f) {
    View::MeshData mesh;
    mesh.vertexes = {
        {{-1.f, -1.f, z}, {0.f, 0.f}},
        {{ 1.f, -1.f, z}, {1.f, 0.f}},
        {{ 1.f,  1.f, z}, {1.f, 1.f}},
        {{-1.f,  1.f, z}, {0.f, 1.f}},
    };
    mesh.indices = {0, 1, 2, 0, 2, 3};
    return renderer_->createVertexArrayObject(mesh.makeVertexArray());
  }

  RendererType backend_ = Renderer_SOFT;
  std::shared_ptr<Renderer> renderer_;
};

TEST_P(RHIBackendTest, CapsAndLifecycle) {
  EXPECT_EQ(renderer_->type(), backend_);
  const RendererCaps &caps = renderer_->caps();
  if (backend_ == Renderer_OPENGL) {
    EXPECT_FALSE(caps.reverseZ);
    EXPECT_FALSE(caps.depthZeroToOne);
  } else {
    EXPECT_TRUE(caps.reverseZ);
    EXPECT_TRUE(caps.depthZeroToOne);
  }
  renderer_->beginFrame();
  renderer_->endFrame();
  renderer_->waitIdle();
}

TEST_P(RHIBackendTest, ClearColorAndCustomClearDepth) {
  const int W = 32, H = 32;
  TextureDesc colorDesc{W, H, TextureType_2D, TextureFormat_RGBA8, TextureUsage_AttachmentColor, false, false, ""};
  TextureDesc depthDesc{W, H, TextureType_2D, TextureFormat_FLOAT32, TextureUsage_AttachmentDepth, false, false, ""};

  auto colorTex = renderer_->createTexture(colorDesc);
  colorTex->initImageData();
  auto depthTex = renderer_->createTexture(depthDesc);
  depthTex->initImageData();

  auto fbo = renderer_->createFrameBuffer(true);
  fbo->setColorAttachment(colorTex, 0);
  fbo->setDepthAttachment(depthTex);
  ASSERT_TRUE(fbo->isValid());

  ClearStates cs{};
  cs.colorFlag = true;
  cs.depthFlag = true;
  cs.clearColor = glm::vec4(0.2f, 0.4f, 0.8f, 1.0f);
  cs.clearDepth = 0.25f;

  renderer_->beginFrame();
  renderer_->beginRenderPass(fbo, cs);
  renderer_->setViewPort(0, 0, W, H);
  renderer_->endRenderPass();
  renderer_->endFrame();
  renderer_->waitIdle();

  std::vector<RGBA> color(W * H);
  ASSERT_TRUE(colorTex->readPixels(0, 0, color.data(), color.size() * sizeof(RGBA)));
  EXPECT_NEAR(color[0].r, 51, 2);
  EXPECT_NEAR(color[0].g, 102, 2);
  EXPECT_NEAR(color[0].b, 204, 2);
  EXPECT_EQ(color[0].a, 255);

  std::vector<float> depth(W * H);
  ASSERT_TRUE(depthTex->readPixels(0, 0, depth.data(), depth.size() * sizeof(float)));
  EXPECT_NEAR(depth[0], 0.25f, 1e-3f);
  EXPECT_NEAR(depth[W * H - 1], 0.25f, 1e-3f);
}

TEST_P(RHIBackendTest, TextureUploadAndReadbackRGBA8AndFloat32) {
  // RGBA8 2D round-trip
  {
    const int W = 8, H = 8;
    TextureDesc desc{W, H, TextureType_2D, TextureFormat_RGBA8, TextureUsage_Sampler | TextureUsage_UploadData, false, false, ""};
    auto tex = renderer_->createTexture(desc);
    SamplerDesc sd{};
    sd.filterMin = Filter_LINEAR;
    sd.filterMag = Filter_LINEAR;
    tex->setSamplerDesc(sd);

    auto src = Buffer<RGBA>::makeLayout(W, H, Layout_Linear);
    for (int y = 0; y < H; y++) {
      for (int x = 0; x < W; x++) {
        src->set(x, y, RGBA(x * 30, y * 30, (x + y) * 15, 255));
      }
    }
    tex->setImageData({src});

    std::vector<RGBA> dst(W * H);
    ASSERT_TRUE(tex->readPixels(0, 0, dst.data(), dst.size() * sizeof(RGBA)));
    for (int y = 0; y < H; y++) {
      for (int x = 0; x < W; x++) {
        EXPECT_EQ(dst[y * W + x], *src->get(x, y));
      }
    }
  }

  // FLOAT32 non-depth color texture round-trip
  {
    const int W = 4, H = 4;
    TextureDesc desc{W, H, TextureType_2D, TextureFormat_FLOAT32, TextureUsage_Sampler | TextureUsage_UploadData, false, false, ""};
    auto tex = renderer_->createTexture(desc);

    auto src = Buffer<float>::makeLayout(W, H, Layout_Linear);
    for (int y = 0; y < H; y++) {
      for (int x = 0; x < W; x++) {
        src->set(x, y, static_cast<float>(y * W + x) * 0.125f);
      }
    }
    tex->setImageData({src});

    std::vector<float> dst(W * H, -1.f);
    ASSERT_TRUE(tex->readPixels(0, 0, dst.data(), dst.size() * sizeof(float)));
    for (int y = 0; y < H; y++) {
      for (int x = 0; x < W; x++) {
        EXPECT_NEAR(dst[y * W + x], *src->get(x, y), 1e-5f);
      }
    }
  }
}

TEST_P(RHIBackendTest, ArbitraryBindOrderPartialUniformSubDataAndSubViewport) {
  auto prog = createBasicShader();
  if (!prog) {
    GTEST_SKIP() << "GLSL shaders directory not available";
  }

  const int W = 32, H = 32;
  TextureDesc colorDesc{W, H, TextureType_2D, TextureFormat_RGBA8, TextureUsage_AttachmentColor, false, false, ""};
  auto colorTex = renderer_->createTexture(colorDesc);
  colorTex->initImageData();
  auto fbo = renderer_->createFrameBuffer(true);
  fbo->setColorAttachment(colorTex, 0);

  auto vao = createFullscreenQuadVAO(0.5f);
  auto uboModel = renderer_->createUniformBlock("UniformsModel", sizeof(View::UniformsModel));
  auto uboMat = renderer_->createUniformBlock("UniformsMaterial", sizeof(View::UniformsMaterial));

  View::UniformsModel um{};
  um.u_modelViewProjectionMatrix = glm::mat4(1.f);
  uboModel->setData(&um, sizeof(um));

  View::UniformsMaterial umat{};
  umat.u_baseColor = glm::vec4(1.f, 0.f, 0.f, 1.f);
  uboMat->setData(&umat, sizeof(umat));

  auto res = std::make_shared<ShaderResources>();
  res->blocks[View::UniformBlock_Model] = uboModel;
  res->blocks[View::UniformBlock_Material] = uboMat;

  RenderStates rs{};
  rs.cullFace = false;
  auto pipe = renderer_->createPipelineStates(rs);

  ClearStates cs{};
  cs.colorFlag = true;
  cs.clearColor = glm::vec4(0.f, 0.f, 0.f, 1.f);

  // Deliberately call setPipelineStates & setShaderResources BEFORE setShaderProgram & setVertexArrayObject
  renderer_->beginFrame();
  renderer_->beginRenderPass(fbo, cs);
  renderer_->setViewPort(8, 8, 16, 16);
  renderer_->setPipelineStates(pipe);
  renderer_->setShaderResources(res);
  renderer_->setShaderProgram(prog);
  renderer_->setVertexArrayObject(vao);
  renderer_->draw();

  // Partial uniform update (only u_baseColor at non-zero offset) for a second draw into right-top corner
  glm::vec4 green(0.f, 1.f, 0.f, 1.f);
  uboMat->setSubData(&green, sizeof(green), static_cast<int>(offsetof(View::UniformsMaterial, u_baseColor)));
  renderer_->setViewPort(16, 16, 8, 8);
  renderer_->draw();

  renderer_->endRenderPass();
  renderer_->endFrame();
  renderer_->waitIdle();

  std::vector<RGBA> pixels(W * H);
  ASSERT_TRUE(colorTex->readPixels(0, 0, pixels.data(), pixels.size() * sizeof(RGBA)));
  EXPECT_EQ(pixels[2 * W + 2], RGBA(0, 0, 0, 255));       // outside viewport
  EXPECT_EQ(pixels[10 * W + 10], RGBA(255, 0, 0, 255));   // first draw (red)
  EXPECT_EQ(pixels[20 * W + 20], RGBA(0, 255, 0, 255));   // second draw after setSubData (green)
}

TEST_P(RHIBackendTest, HighDrawCallCountAndDynamicVertexUpdate) {
  auto prog = createBasicShader();
  if (!prog) {
    GTEST_SKIP() << "GLSL shaders directory not available";
  }

  const int W = 32, H = 32;
  TextureDesc colorDesc{W, H, TextureType_2D, TextureFormat_RGBA8, TextureUsage_AttachmentColor, false, false, ""};
  auto colorTex = renderer_->createTexture(colorDesc);
  colorTex->initImageData();
  auto fbo = renderer_->createFrameBuffer(true);
  fbo->setColorAttachment(colorTex, 0);

  auto vao = createFullscreenQuadVAO(0.5f);
  auto uboModel = renderer_->createUniformBlock("UniformsModel", sizeof(View::UniformsModel));
  auto uboMat = renderer_->createUniformBlock("UniformsMaterial", sizeof(View::UniformsMaterial));

  View::UniformsModel um{};
  um.u_modelViewProjectionMatrix = glm::mat4(1.f);
  uboModel->setData(&um, sizeof(um));

  auto res = std::make_shared<ShaderResources>();
  res->blocks[View::UniformBlock_Model] = uboModel;
  res->blocks[View::UniformBlock_Material] = uboMat;

  RenderStates rs{};
  rs.cullFace = false;
  auto pipe = renderer_->createPipelineStates(rs);

  ClearStates cs{};
  cs.colorFlag = true;
  cs.clearColor = glm::vec4(0.f, 0.f, 0.f, 1.f);

  // 80 draws in a single frame (> old 64 Vulkan descriptor pool cap!)
  renderer_->beginFrame();
  renderer_->beginRenderPass(fbo, cs);
  renderer_->setViewPort(0, 0, W, H);
  renderer_->setVertexArrayObject(vao);
  renderer_->setShaderProgram(prog);
  renderer_->setShaderResources(res);
  renderer_->setPipelineStates(pipe);

  for (int i = 0; i < 80; i++) {
    View::UniformsMaterial umat{};
    umat.u_baseColor = glm::vec4(0.f, 0.f, (i == 79) ? 1.f : 0.2f, 1.f);
    uboMat->setData(&umat, sizeof(umat));
    renderer_->draw();
  }
  renderer_->endRenderPass();
  renderer_->endFrame();
  renderer_->waitIdle();

  std::vector<RGBA> pixels(W * H);
  ASSERT_TRUE(colorTex->readPixels(0, 0, pixels.data(), pixels.size() * sizeof(RGBA)));
  EXPECT_EQ(pixels[16 * W + 16], RGBA(0, 0, 255, 255));

  // Dynamic vertex update: shrink quad to bottom-left quadrant only
  View::MeshData smallQuad;
  smallQuad.vertexes = {
      {{-1.f, -1.f, 0.5f}, {0.f, 0.f}},
      {{ 0.f, -1.f, 0.5f}, {1.f, 0.f}},
      {{ 0.f,  0.f, 0.5f}, {1.f, 1.f}},
      {{-1.f,  0.f, 0.5f}, {0.f, 1.f}},
  };
  smallQuad.indices = {0, 1, 2, 0, 2, 3};
  VertexArray smallVa = smallQuad.makeVertexArray();
  vao->updateVertexData(smallVa.vertexesBuffer, smallVa.vertexesBufferLength);

  renderer_->beginFrame();
  renderer_->beginRenderPass(fbo, cs);
  renderer_->setViewPort(0, 0, W, H);
  renderer_->draw();
  renderer_->endRenderPass();
  renderer_->endFrame();
  renderer_->waitIdle();

  ASSERT_TRUE(colorTex->readPixels(0, 0, pixels.data(), pixels.size() * sizeof(RGBA)));
  EXPECT_EQ(pixels[4 * W + 4], RGBA(0, 0, 255, 255));
  EXPECT_EQ(pixels[24 * W + 24], RGBA(0, 0, 0, 255));
}

INSTANTIATE_TEST_SUITE_P(
    AllBackends,
    RHIBackendTest,
    ::testing::Values(Renderer_SOFT, Renderer_OPENGL, Renderer_Vulkan),
    [](const ::testing::TestParamInfo<RendererType> &info) {
      return std::string(SoftGL::Test::rendererTypeName(info.param));
    });

// ---------------------------------------------------------------------------
// OpenGL GLSL 450 -> 330 Preprocessor sanity test
// ---------------------------------------------------------------------------

TEST(GLSLPreprocessTest, ConvertsVulkanLayoutQualifiersCleanly) {
  if (!SoftGL::Test::SharedHeadlessGL::ensureInitialized()) {
    GTEST_SKIP() << "Headless OpenGL context unavailable";
  }

  const std::string vs = R"(
layout (location = 0) in vec3 a_pos;
layout (location = 0) out vec2 v_uv;
layout (binding = 0, std140) uniform UniformsModel {
    mat4 u_mvp;
};
// layout (binding = 99) uniform comment_should_stay_commented;
void main() {
    gl_Position = u_mvp * vec4(a_pos, 1.0);
    v_uv = a_pos.xy;
}
)";

  const std::string fs = R"(
layout (location = 0) in vec2 v_uv;
layout (location = 0) out vec4 FragColor;
layout (binding = 1) uniform sampler2D u_tex;
void main() {
    FragColor = texture(u_tex, v_uv);
}
)";

  ProgramGLSL prog;
  EXPECT_TRUE(prog.loadSource(vs, fs));
  EXPECT_FALSE(prog.empty());
}

}  // namespace
}  // namespace SoftGL
