/*
 * SoftGLRender Unit Tests - Software Renderer Pipeline & Internals
 */

#include <gtest/gtest.h>

#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <vector>

#include "Render/Software/BlendSoft.h"
#include "Render/Software/DepthSoft.h"
#include "Render/Software/RendererSoft.h"
#include "Render/Software/SamplerSoft.h"
#include "Render/Software/ShaderProgramSoft.h"
#include "Render/Software/TextureSoft.h"

namespace SoftGL {
namespace {

// ---------------------------------------------------------------------------
// Minimal test shaders for Software pipeline unit tests
// ---------------------------------------------------------------------------

namespace TestShaderColor {

struct ShaderDefines {};

struct ShaderAttributes {
  glm::vec4 a_pos;    // already in clip space (x, y, z, w)
  glm::vec4 a_color;  // RGBA color or pointSize in .a
};

struct ShaderUniforms {
  glm::vec4 u_tint;
  float u_discardThreshold;
};

struct ShaderVaryings {
  glm::vec4 v_color;
};

class Base : public ShaderSoft {
 public:
  CREATE_SHADER_OVERRIDE

  std::vector<std::string> &getDefines() override {
    static std::vector<std::string> defs;
    return defs;
  }

  std::vector<UniformDesc> &getUniformsDesc() override {
    static std::vector<UniformDesc> desc = {
        {"UniformsTest", offsetof(ShaderUniforms, u_tint)},
    };
    return desc;
  }
};

class VS : public Base {
 public:
  CREATE_SHADER_CLONE(VS)
  void shaderMain() override {
    gl->Position = a->a_pos;
    gl->PointSize = a->a_color.a;
    v->v_color = a->a_color;
  }
};

class FS : public Base {
 public:
  CREATE_SHADER_CLONE(FS)
  void shaderMain() override {
    if (v->v_color.r < u->u_discardThreshold) {
      gl->discard = true;
      return;
    }
    gl->FragColor = v->v_color * u->u_tint;
  }
};

}  // namespace TestShaderColor

struct SoftTestFixture {
  RendererSoft renderer;
  std::shared_ptr<FrameBuffer> fbo;
  std::shared_ptr<Texture> colorTex;
  std::shared_ptr<Texture> depthTex;
  std::shared_ptr<ShaderProgram> program;
  std::shared_ptr<UniformBlock> ubo;
  std::shared_ptr<ShaderResources> resources;
  int width = 0;
  int height = 0;

  void init(int w, int h, bool msaa = false) {
    width = w;
    height = h;
    ASSERT_TRUE(renderer.create());

    TextureDesc colorDesc{};
    colorDesc.width = w;
    colorDesc.height = h;
    colorDesc.type = TextureType_2D;
    colorDesc.format = TextureFormat_RGBA8;
    colorDesc.usage = TextureUsage_AttachmentColor | TextureUsage_Sampler;
    colorDesc.multiSample = msaa;
    colorTex = renderer.createTexture(colorDesc);
    colorTex->initImageData();

    TextureDesc depthDesc = colorDesc;
    depthDesc.format = TextureFormat_FLOAT32;
    depthDesc.usage = TextureUsage_AttachmentDepth;
    depthTex = renderer.createTexture(depthDesc);
    depthTex->initImageData();

    fbo = renderer.createFrameBuffer(true);
    fbo->setColorAttachment(colorTex, 0);
    fbo->setDepthAttachment(depthTex);
    ASSERT_TRUE(fbo->isValid());

    program = renderer.createShaderProgram();
    auto *softProg = dynamic_cast<ShaderProgramSoft *>(program.get());
    ASSERT_NE(softProg, nullptr);
    softProg->SetShaders(std::make_shared<TestShaderColor::VS>(),
                         std::make_shared<TestShaderColor::FS>());

    ubo = renderer.createUniformBlock("UniformsTest", sizeof(TestShaderColor::ShaderUniforms));
    TestShaderColor::ShaderUniforms u{glm::vec4(1.f), -1.f};
    ubo->setData(&u, sizeof(u));

    resources = std::make_shared<ShaderResources>();
    resources->blocks[0] = ubo;
  }

  std::shared_ptr<VertexArrayObject> makeVAO(const std::vector<TestShaderColor::ShaderAttributes> &verts,
                                             const std::vector<int32_t> &indices) {
    VertexArray va{};
    va.vertexSize = sizeof(TestShaderColor::ShaderAttributes);
    va.vertexesDesc = {
        {4, sizeof(TestShaderColor::ShaderAttributes), offsetof(TestShaderColor::ShaderAttributes, a_pos)},
        {4, sizeof(TestShaderColor::ShaderAttributes), offsetof(TestShaderColor::ShaderAttributes, a_color)},
    };
    va.vertexesBuffer = reinterpret_cast<uint8_t *>(const_cast<TestShaderColor::ShaderAttributes *>(verts.data()));
    va.vertexesBufferLength = verts.size() * sizeof(TestShaderColor::ShaderAttributes);
    va.indexBuffer = const_cast<int32_t *>(indices.data());
    va.indexBufferLength = indices.size() * sizeof(int32_t);
    return renderer.createVertexArrayObject(va);
  }

  std::vector<RGBA> readColor() {
    std::vector<RGBA> pixels(static_cast<size_t>(width * height));
    EXPECT_TRUE(colorTex->readPixels(0, 0, pixels.data(), pixels.size() * sizeof(RGBA)));
    return pixels;
  }

  std::vector<float> readDepth() {
    std::vector<float> depth(static_cast<size_t>(width * height));
    EXPECT_TRUE(depthTex->readPixels(0, 0, depth.data(), depth.size() * sizeof(float)));
    return depth;
  }
};

// ---------------------------------------------------------------------------
// 1. DepthSoft & BlendSoft
// ---------------------------------------------------------------------------

TEST(SoftwareDepthTest, AllComparisonFunctions) {
  float a = 0.3f, b = 0.5f, eq = 0.5f;
  EXPECT_FALSE(DepthTest(a, b, DepthFunc_NEVER));
  EXPECT_TRUE(DepthTest(a, b, DepthFunc_LESS));
  EXPECT_FALSE(DepthTest(b, a, DepthFunc_LESS));
  EXPECT_TRUE(DepthTest(eq, b, DepthFunc_EQUAL));
  EXPECT_FALSE(DepthTest(a, b, DepthFunc_EQUAL));
  EXPECT_TRUE(DepthTest(a, b, DepthFunc_LEQUAL));
  EXPECT_TRUE(DepthTest(eq, b, DepthFunc_LEQUAL));
  EXPECT_TRUE(DepthTest(b, a, DepthFunc_GREATER));
  EXPECT_FALSE(DepthTest(a, b, DepthFunc_GREATER));
  EXPECT_TRUE(DepthTest(a, b, DepthFunc_NOTEQUAL));
  EXPECT_FALSE(DepthTest(eq, b, DepthFunc_NOTEQUAL));
  EXPECT_TRUE(DepthTest(b, a, DepthFunc_GEQUAL));
  EXPECT_TRUE(DepthTest(eq, b, DepthFunc_GEQUAL));
  EXPECT_TRUE(DepthTest(a, b, DepthFunc_ALWAYS));
}

TEST(SoftwareBlendTest, AlphaAddSubtractMinMax) {
  glm::vec4 src(1.0f, 0.2f, 0.0f, 0.5f);
  glm::vec4 dst(0.0f, 0.8f, 1.0f, 1.0f);

  BlendParameters alphaBlend;
  alphaBlend.SetBlendFactor(BlendFactor_SRC_ALPHA, BlendFactor_ONE_MINUS_SRC_ALPHA);
  glm::vec4 out = calcBlendColor(src, dst, alphaBlend);
  EXPECT_NEAR(out.r, 0.5f, 1e-5f);
  EXPECT_NEAR(out.g, 0.5f, 1e-5f);
  EXPECT_NEAR(out.b, 0.5f, 1e-5f);
  EXPECT_NEAR(out.a, 0.75f, 1e-5f);

  BlendParameters addBlend;
  addBlend.SetBlendFactor(BlendFactor_ONE, BlendFactor_ONE);
  addBlend.SetBlendFunc(BlendFunc_ADD);
  out = calcBlendColor(src, dst, addBlend);
  EXPECT_NEAR(out.r, 1.0f, 1e-5f);
  EXPECT_NEAR(out.g, 1.0f, 1e-5f);

  BlendParameters subBlend;
  subBlend.SetBlendFactor(BlendFactor_ONE, BlendFactor_ONE);
  subBlend.SetBlendFunc(BlendFunc_SUBTRACT);
  out = calcBlendColor(src, dst, subBlend);
  EXPECT_NEAR(out.r, 1.0f, 1e-5f);
  EXPECT_NEAR(out.g, -0.6f, 1e-5f);

  BlendParameters minBlend;
  minBlend.SetBlendFactor(BlendFactor_ONE, BlendFactor_ONE);
  minBlend.SetBlendFunc(BlendFunc_MIN);
  out = calcBlendColor(src, dst, minBlend);
  EXPECT_NEAR(out.r, 0.0f, 1e-5f);
  EXPECT_NEAR(out.g, 0.2f, 1e-5f);

  BlendParameters maxBlend;
  maxBlend.SetBlendFactor(BlendFactor_ONE, BlendFactor_ONE);
  maxBlend.SetBlendFunc(BlendFunc_MAX);
  out = calcBlendColor(src, dst, maxBlend);
  EXPECT_NEAR(out.r, 1.0f, 1e-5f);
  EXPECT_NEAR(out.g, 0.8f, 1e-5f);
}

// ---------------------------------------------------------------------------
// 2. SamplerSoft (Wrap modes, independent S/T, filterMin/Mag, Mipmaps, Cube)
// ---------------------------------------------------------------------------

TEST(SoftwareSamplerTest, WrapScalarAndSimdParity) {
  const WrapMode modes[] = {Wrap_REPEAT, Wrap_MIRRORED_REPEAT, Wrap_CLAMP_TO_EDGE, Wrap_CLAMP_TO_BORDER};
  const int sizes[] = {8, 13};  // power-of-2 and non-power-of-2
  const int32_t coords[4] = {-9, -1, 5, 19};

  for (WrapMode mode : modes) {
    for (int n : sizes) {
      SimdI4 mask = SimdI4::splat(-1);
      SimdI4 simdRes = wrapCoord4(SimdI4::load(coords), n, mode, mask);
      alignas(16) int32_t outC[4], outM[4];
      simdRes.store(outC);
      mask.store(outM);

      for (int i = 0; i < 4; i++) {
        bool inBounds = true;
        int scalarRes = wrapCoordScalar(coords[i], n, mode, inBounds);
        EXPECT_EQ(outM[i] != 0, inBounds);
        if (inBounds) {
          EXPECT_EQ(outC[i], scalarRes) << "mode=" << mode << " n=" << n << " coord=" << coords[i];
        }
      }
    }
  }
}

TEST(SoftwareSamplerTest, IndependentWrapSTAndFilterMag) {
  TextureDesc desc{};
  desc.width = 2;
  desc.height = 2;
  desc.type = TextureType_2D;
  desc.format = TextureFormat_RGBA8;
  desc.usage = TextureUsage_Sampler;

  auto tex = std::make_shared<TextureSoft<RGBA>>(desc);
  SamplerDesc sd{};
  sd.wrapS = Wrap_REPEAT;
  sd.wrapT = Wrap_CLAMP_TO_BORDER;
  sd.borderColor = Border_WHITE;
  sd.filterMin = Filter_NEAREST;
  sd.filterMag = Filter_LINEAR;
  tex->setSamplerDesc(sd);

  auto buf = Buffer<RGBA>::makeLayout(2, 2, Layout_Linear);
  buf->set(0, 0, RGBA(255, 0, 0, 255));
  buf->set(1, 0, RGBA(0, 255, 0, 255));
  buf->set(0, 1, RGBA(0, 0, 255, 255));
  buf->set(1, 1, RGBA(0, 0, 0, 255));
  tex->setImageData({buf});

  Sampler2DSoft<RGBA> sampler;
  sampler.setTexture(tex);

  // V > 1.0 hits CLAMP_TO_BORDER (WHITE), while U > 1.0 repeats
  glm::vec4 borderSample = sampler.texture2DLodFloat4(glm::vec2(1.25f, 2.5f), 0.f);
  EXPECT_NEAR(borderSample.r, 1.0f, 1e-3f);
  EXPECT_NEAR(borderSample.g, 1.0f, 1e-3f);
  EXPECT_NEAR(borderSample.b, 1.0f, 1e-3f);

  // Magnification (lod == 0) uses filterMag (LINEAR), so center (0.5, 0.5) averages all 4 texels
  glm::vec4 magSample = sampler.texture2DLodFloat4(glm::vec2(0.5f, 0.5f), 0.f);
  EXPECT_NEAR(magSample.r, 0.25f, 1e-2f);
  EXPECT_NEAR(magSample.g, 0.25f, 1e-2f);
  EXPECT_NEAR(magSample.b, 0.25f, 1e-2f);

  // Minification (lod > 0) uses filterMin (NEAREST), returning an exact single texel
  glm::vec4 minSample = sampler.texture2DLodFloat4(glm::vec2(0.1f, 0.1f), 1.0f);
  EXPECT_NEAR(minSample.r, 1.0f, 1e-3f);
  EXPECT_NEAR(minSample.g, 0.0f, 1e-3f);
}

TEST(SoftwareSamplerTest, CubeFaceProjectionSimdParity) {
  const glm::vec3 dirs[6] = {
      {1.0f, 0.2f, -0.3f}, {-1.0f, -0.1f, 0.4f},
      {0.2f, 1.0f, 0.3f},  {-0.2f, -1.0f, -0.3f},
      {0.3f, -0.2f, 1.0f}, {-0.3f, 0.2f, -1.0f},
  };
  for (int base = 0; base < 6; base += 2) {
    glm::vec3 d0 = dirs[base % 6], d1 = dirs[(base + 1) % 6], d2 = dirs[(base + 2) % 6], d3 = dirs[(base + 3) % 6];
    alignas(16) int32_t faces[4];
    SimdF4 u4, v4;
    BaseSamplerCube<RGBA>::convertXYZ2UV4(
        SimdF4::set(d0.x, d1.x, d2.x, d3.x),
        SimdF4::set(d0.y, d1.y, d2.y, d3.y),
        SimdF4::set(d0.z, d1.z, d2.z, d3.z),
        faces, u4, v4);
    alignas(16) float uArr[4], vArr[4];
    u4.store(uArr);
    v4.store(vArr);

    const glm::vec3 batch[4] = {d0, d1, d2, d3};
    for (int i = 0; i < 4; i++) {
      int sf = -1;
      float su = 0.f, sv = 0.f;
      BaseSamplerCube<RGBA>::convertXYZ2UV(batch[i].x, batch[i].y, batch[i].z, &sf, &su, &sv);
      EXPECT_EQ(faces[i], sf);
      EXPECT_NEAR(uArr[i], su, 1e-5f);
      EXPECT_NEAR(vArr[i], sv, 1e-5f);
    }
  }
}

// ---------------------------------------------------------------------------
// 3. RendererSoft Pipeline Unit Tests
// ---------------------------------------------------------------------------

TEST(SoftwarePipelineTest, EarlyZDoesNotPolluteDepthOnDiscard) {
  SoftTestFixture fix;
  fix.init(32, 32);
  fix.renderer.setEnableEarlyZ(true);

  // Front triangle (z = 0.2): red channel = 0.0 -> will be discarded when u_discardThreshold = 0.5
  auto frontVao = fix.makeVAO({
      {{-1.f, -1.f, 0.2f, 1.f}, {0.f, 0.f, 1.f, 1.f}},
      {{ 1.f, -1.f, 0.2f, 1.f}, {0.f, 0.f, 1.f, 1.f}},
      {{ 0.f,  1.f, 0.2f, 1.f}, {0.f, 0.f, 1.f, 1.f}},
  }, {0, 1, 2});

  // Back triangle (z = 0.6): green + red = 1.0 -> will NOT be discarded
  auto backVao = fix.makeVAO({
      {{-1.f, -1.f, 0.6f, 1.f}, {1.f, 1.f, 0.f, 1.f}},
      {{ 1.f, -1.f, 0.6f, 1.f}, {1.f, 1.f, 0.f, 1.f}},
      {{ 0.f,  1.f, 0.6f, 1.f}, {1.f, 1.f, 0.f, 1.f}},
  }, {0, 1, 2});

  RenderStates rs{};
  rs.depthTest = true;
  rs.depthMask = true;
  rs.depthFunc = DepthFunc_LESS;
  auto pipeline = fix.renderer.createPipelineStates(rs);

  TestShaderColor::ShaderUniforms u{glm::vec4(1.f), 0.5f};
  fix.ubo->setData(&u, sizeof(u));

  ClearStates cs{};
  cs.colorFlag = true;
  cs.depthFlag = true;
  cs.clearColor = glm::vec4(0.f, 0.f, 0.f, 1.f);
  cs.clearDepth = 1.f;

  fix.renderer.beginRenderPass(fix.fbo, cs);
  fix.renderer.setViewPort(0, 0, 32, 32);
  fix.renderer.setShaderProgram(fix.program);
  fix.renderer.setShaderResources(fix.resources);
  fix.renderer.setPipelineStates(pipeline);

  fix.renderer.setVertexArrayObject(frontVao);
  fix.renderer.draw();

  fix.renderer.setVertexArrayObject(backVao);
  fix.renderer.draw();
  fix.renderer.endRenderPass();

  auto pixels = fix.readColor();
  auto depth = fix.readDepth();
  RGBA center = pixels[16 * 32 + 16];
  // Back yellow triangle must be visible because front triangle was discarded
  EXPECT_EQ(center, RGBA(255, 255, 0, 255));
  EXPECT_NEAR(depth[16 * 32 + 16], 0.6f, 1e-4f);
}

TEST(SoftwarePipelineTest, TopLeftRuleNoDoubleBlendOnSharedEdge) {
  SoftTestFixture fix;
  fix.init(32, 32);

  // Two adjacent half-alpha red triangles covering full screen, sharing the diagonal (-1,-1) -> (1,1)
  auto quadVao = fix.makeVAO({
      {{-1.f, -1.f, 0.5f, 1.f}, {1.f, 0.f, 0.f, 0.5f}},
      {{ 1.f, -1.f, 0.5f, 1.f}, {1.f, 0.f, 0.f, 0.5f}},
      {{ 1.f,  1.f, 0.5f, 1.f}, {1.f, 0.f, 0.f, 0.5f}},
      {{-1.f,  1.f, 0.5f, 1.f}, {1.f, 0.f, 0.f, 0.5f}},
  }, {0, 1, 2, 0, 2, 3});

  RenderStates rs{};
  rs.blend = true;
  rs.blendParams.SetBlendFactor(BlendFactor_SRC_ALPHA, BlendFactor_ONE_MINUS_SRC_ALPHA);
  auto pipeline = fix.renderer.createPipelineStates(rs);

  ClearStates cs{};
  cs.colorFlag = true;
  cs.clearColor = glm::vec4(0.f, 0.f, 0.f, 1.f);

  fix.renderer.beginRenderPass(fix.fbo, cs);
  fix.renderer.setViewPort(0, 0, 32, 32);
  fix.renderer.setVertexArrayObject(quadVao);
  fix.renderer.setShaderProgram(fix.program);
  fix.renderer.setShaderResources(fix.resources);
  fix.renderer.setPipelineStates(pipeline);
  fix.renderer.draw();
  fix.renderer.endRenderPass();

  auto pixels = fix.readColor();
  // Every single interior pixel (including along the diagonal!) must be blended exactly ONCE (~127, not ~191)
  for (int y = 1; y < 31; y++) {
    for (int x = 1; x < 31; x++) {
      RGBA c = pixels[y * 32 + x];
      EXPECT_NEAR(c.r, 127, 2) << "Double-blending or gap at (" << x << ", " << y << ")";
    }
  }
}

TEST(SoftwarePipelineTest, NearPlaneZeroToWClippingAndLineClipping) {
  SoftTestFixture fix;
  fix.init(32, 32);

  // 1) Triangle with one vertex behind near plane (z = -0.5 < 0) and two inside (z = 0.5)
  auto triVao = fix.makeVAO({
      {{-0.5f, -0.5f, -0.5f, 1.f}, {1.f, 0.f, 0.f, 1.f}},
      {{ 0.8f, -0.5f,  0.5f, 1.f}, {1.f, 0.f, 0.f, 1.f}},
      {{ 0.0f,  0.8f,  0.5f, 1.f}, {1.f, 0.f, 0.f, 1.f}},
  }, {0, 1, 2});

  RenderStates rsTri{};
  rsTri.depthTest = true;
  auto pipeTri = fix.renderer.createPipelineStates(rsTri);

  ClearStates cs{};
  cs.colorFlag = true;
  cs.depthFlag = true;
  cs.clearColor = glm::vec4(0.f, 0.f, 0.f, 1.f);
  cs.clearDepth = 1.f;

  fix.renderer.beginRenderPass(fix.fbo, cs);
  fix.renderer.setViewPort(0, 0, 32, 32);
  fix.renderer.setVertexArrayObject(triVao);
  fix.renderer.setShaderProgram(fix.program);
  fix.renderer.setShaderResources(fix.resources);
  fix.renderer.setPipelineStates(pipeTri);
  fix.renderer.draw();
  fix.renderer.endRenderPass();

  auto pixels = fix.readColor();
  int redPixels = 0;
  for (const auto &p : pixels) {
    if (p.r > 200) redPixels++;
  }
  EXPECT_GT(redPixels, 20);
  // Corner (-0.5, -0.5) was behind z=0 and must have been clipped off
  EXPECT_EQ(pixels[8 * 32 + 8].r, 0);

  // 2) Line with BOTH endpoints outside frustum (-2, 0) to (+2, 0) plus a zero-length line
  auto lineVao = fix.makeVAO({
      {{-2.0f, 0.0f, 0.5f, 1.f}, {0.f, 1.f, 0.f, 1.f}},
      {{ 2.0f, 0.0f, 0.5f, 1.f}, {0.f, 1.f, 0.f, 1.f}},
      {{ 0.0f, 0.5f, 0.5f, 1.f}, {0.f, 0.f, 1.f, 1.f}},
      {{ 0.0f, 0.5f, 0.5f, 1.f}, {0.f, 0.f, 1.f, 1.f}},
  }, {0, 1, 2, 3});

  RenderStates rsLine{};
  rsLine.primitiveType = Primitive_LINE;
  auto pipeLine = fix.renderer.createPipelineStates(rsLine);

  fix.renderer.beginRenderPass(fix.fbo, cs);
  fix.renderer.setViewPort(0, 0, 32, 32);
  fix.renderer.setVertexArrayObject(lineVao);
  fix.renderer.setShaderProgram(fix.program);
  fix.renderer.setShaderResources(fix.resources);
  fix.renderer.setPipelineStates(pipeLine);
  fix.renderer.draw();
  fix.renderer.endRenderPass();

  pixels = fix.readColor();
  // Clipped line must span symmetrically across y = 16 from left edge to right edge
  int greenOnRow16 = 0;
  for (int x = 0; x < 32; x++) {
    if (pixels[16 * 32 + x].g > 200) greenOnRow16++;
  }
  EXPECT_GE(greenOnRow16, 30);
}

TEST(SoftwarePipelineTest, PerVertexPointSizeAndNonZeroViewport) {
  SoftTestFixture fix;
  fix.init(32, 32);

  // Two points in one draw call with different gl_PointSize (stored in a_color.a): 2px vs 6px
  auto ptVao = fix.makeVAO({
      {{-0.5f, 0.0f, 0.5f, 1.f}, {1.f, 0.f, 0.f, 2.f}},
      {{ 0.5f, 0.0f, 0.5f, 1.f}, {0.f, 1.f, 0.f, 6.f}},
  }, {0, 1});

  RenderStates rsPt{};
  rsPt.primitiveType = Primitive_POINT;
  auto pipePt = fix.renderer.createPipelineStates(rsPt);

  ClearStates cs{};
  cs.colorFlag = true;
  cs.clearColor = glm::vec4(0.f, 0.f, 0.f, 1.f);

  fix.renderer.beginRenderPass(fix.fbo, cs);
  fix.renderer.setViewPort(0, 0, 32, 32);
  fix.renderer.setVertexArrayObject(ptVao);
  fix.renderer.setShaderProgram(fix.program);
  fix.renderer.setShaderResources(fix.resources);
  fix.renderer.setPipelineStates(pipePt);
  fix.renderer.draw();
  fix.renderer.endRenderPass();

  auto pixels = fix.readColor();
  int redCount = 0, greenCount = 0;
  for (const auto &p : pixels) {
    if (p.r > 200) redCount++;
    if (p.g > 200) greenCount++;
  }
  EXPECT_EQ(redCount, 4);     // 2x2
  EXPECT_EQ(greenCount, 36);  // 6x6

  // Non-zero viewport: render full-screen blue quad into sub-rect (8, 8, 16, 16)
  auto quadVao = fix.makeVAO({
      {{-1.f, -1.f, 0.5f, 1.f}, {0.f, 0.f, 1.f, 1.f}},
      {{ 1.f, -1.f, 0.5f, 1.f}, {0.f, 0.f, 1.f, 1.f}},
      {{ 1.f,  1.f, 0.5f, 1.f}, {0.f, 0.f, 1.f, 1.f}},
      {{-1.f,  1.f, 0.5f, 1.f}, {0.f, 0.f, 1.f, 1.f}},
  }, {0, 1, 2, 0, 2, 3});
  auto pipeTri = fix.renderer.createPipelineStates({});

  fix.renderer.beginRenderPass(fix.fbo, cs);
  fix.renderer.setViewPort(8, 8, 16, 16);
  fix.renderer.setVertexArrayObject(quadVao);
  fix.renderer.setShaderProgram(fix.program);
  fix.renderer.setShaderResources(fix.resources);
  fix.renderer.setPipelineStates(pipeTri);
  fix.renderer.draw();
  fix.renderer.endRenderPass();

  pixels = fix.readColor();
  EXPECT_EQ(pixels[16 * 32 + 16], RGBA(0, 0, 255, 255));  // inside sub-viewport
  EXPECT_EQ(pixels[2 * 32 + 2], RGBA(0, 0, 0, 255));      // outside sub-viewport
  EXPECT_EQ(pixels[30 * 32 + 30], RGBA(0, 0, 0, 255));    // outside sub-viewport
}

TEST(SoftwarePipelineTest, MSAA4xResolvesOnEndRenderPass) {
  SoftTestFixture fix;
  fix.init(32, 32, true);

  auto leftVao = fix.makeVAO({
      {{-1.f, -1.f, 0.5f, 1.f}, {1.f, 0.f, 0.f, 1.f}},
      {{ 0.f, -1.f, 0.5f, 1.f}, {1.f, 0.f, 0.f, 1.f}},
      {{ 0.f,  1.f, 0.5f, 1.f}, {1.f, 0.f, 0.f, 1.f}},
  }, {0, 1, 2});

  auto rightVao = fix.makeVAO({
      {{0.f, -1.f, 0.5f, 1.f}, {0.f, 1.f, 0.f, 1.f}},
      {{1.f, -1.f, 0.5f, 1.f}, {0.f, 1.f, 0.f, 1.f}},
      {{1.f,  1.f, 0.5f, 1.f}, {0.f, 1.f, 0.f, 1.f}},
  }, {0, 1, 2});

  auto pipe = fix.renderer.createPipelineStates({});
  ClearStates cs{};
  cs.colorFlag = true;
  cs.clearColor = glm::vec4(0.f, 0.f, 0.f, 1.f);

  fix.renderer.beginRenderPass(fix.fbo, cs);
  fix.renderer.setViewPort(0, 0, 32, 32);
  fix.renderer.setShaderProgram(fix.program);
  fix.renderer.setShaderResources(fix.resources);
  fix.renderer.setPipelineStates(pipe);

  fix.renderer.setVertexArrayObject(leftVao);
  fix.renderer.draw();
  fix.renderer.setVertexArrayObject(rightVao);
  fix.renderer.draw();
  fix.renderer.endRenderPass();

  auto pixels = fix.readColor();
  EXPECT_EQ(pixels[8 * 32 + 12], RGBA(255, 0, 0, 255));
  EXPECT_EQ(pixels[8 * 32 + 24], RGBA(0, 255, 0, 255));
}

// ---------------------------------------------------------------------------
// 4. Barycentric SIMD SSE/AVX2 tail regression (migrated from standalone test)
// ---------------------------------------------------------------------------

static uint32_t floatBits(float x) {
  uint32_t u = 0;
  std::memcpy(&u, &x, sizeof(u));
  return u;
}

TEST(SoftwareSimdTest, InterpolateBarycentricSimdTailAndSignedZero) {
  constexpr size_t maxN = 64;
  alignas(32) float in0[maxN], in1[maxN], in2[maxN], out[maxN];
  const float *varsIn[3] = {in0, in1, in2};

  // Signed-zero preservation across AVX2 + SSE FMA lanes
  const size_t tailSizes[] = {12, 13, 14, 15, 20, 21, 22, 23, 28, 36, 44, 60};
  for (size_t n : tailSizes) {
    for (size_t i = 0; i < maxN; i++) {
      in0[i] = in1[i] = in2[i] = -0.0f;
      out[i] = 1.0f;
    }
    glm::aligned_vec4 bc(1.0f, 1.0f, 1.0f, 0.0f);
    RendererSoft::interpolateBarycentricSIMD(out, varsIn, n, bc);

    size_t sseStart = n & ~size_t(7);
    size_t sseEnd = sseStart + ((n - sseStart) & ~size_t(3));
    for (size_t i = 0; i < sseEnd; i++) {
      EXPECT_EQ(floatBits(out[i]), 0x80000000u) << "n=" << n << " i=" << i;
    }
    for (size_t i = n; i < maxN; i++) {
      EXPECT_EQ(floatBits(out[i]), floatBits(1.0f)) << "sentinel overwritten n=" << n << " i=" << i;
    }
  }

  // Exact parity against scalar FMA across all lengths 0..64
  for (size_t n = 0; n <= maxN; n++) {
    for (size_t i = 0; i < maxN; i++) {
      in0[i] = float(i + 1) * 0.33333334f - 4.0f;
      in1[i] = float(maxN - i) * 0.2173913f - 3.0f;
      in2[i] = float(int(i) - 32) * 0.14285715f;
      out[i] = 999.0f;
    }
    glm::aligned_vec4 bc(0.25f, 0.5f, 0.25f, 0.0f);
    RendererSoft::interpolateBarycentricSIMD(out, varsIn, n, bc);

    for (size_t i = 0; i < n; i++) {
      float expected = std::fma(in2[i], bc[2], std::fma(in1[i], bc[1], in0[i] * bc[0]));
      EXPECT_NEAR(out[i], expected, 1e-6f) << "n=" << n << " i=" << i;
    }
    for (size_t i = n; i < maxN; i++) {
      EXPECT_EQ(floatBits(out[i]), floatBits(999.0f)) << "tail guard n=" << n << " i=" << i;
    }
  }
}

}  // namespace
}  // namespace SoftGL
