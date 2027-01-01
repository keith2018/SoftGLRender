/*
 * SoftGLRender
 * @author 	: keith@robot9.me
 *
 */

#pragma once

#include <cstdint>
#include "Base/Geometry.h"
#include "Base/ThreadPool.h"
#include "Render/Renderer.h"
#include "Render/Software/FramebufferSoft.h"
#include "Render/Software/RendererInternal.h"
#include "Render/Software/VertexSoft.h"

namespace SoftGL {

class RendererSoft : public Renderer {
 public:
  RendererType type() const override { return Renderer_SOFT; }
  const RendererCaps &caps() const override { return caps_; }

  // resources
  std::shared_ptr<FrameBuffer> createFrameBuffer(bool offscreen) override;
  std::shared_ptr<Texture> createTexture(const TextureDesc &desc) override;
  std::shared_ptr<VertexArrayObject> createVertexArrayObject(const VertexArray &vertexArray) override;
  std::shared_ptr<ShaderProgram> createShaderProgram() override;
  std::shared_ptr<PipelineStates> createPipelineStates(const RenderStates &renderStates) override;
  std::shared_ptr<UniformBlock> createUniformBlock(const std::string &name, int size) override;
  std::shared_ptr<UniformSampler> createUniformSampler(const std::string &name, const TextureDesc &desc) override;

  // pipeline
  void beginRenderPass(const std::shared_ptr<FrameBuffer> &frameBuffer, const ClearStates &states) override;
  void setViewPort(int x, int y, int width, int height) override;
  void setVertexArrayObject(const std::shared_ptr<VertexArrayObject> &vao) override;
  void setShaderProgram(const std::shared_ptr<ShaderProgram> &program) override;
  void setShaderResources(const std::shared_ptr<ShaderResources> &resources) override;
  void setPipelineStates(const std::shared_ptr<PipelineStates> &states) override;
  void draw() override;
  void endRenderPass() override;
  void waitIdle() override;

 public:
  inline void setEnableEarlyZ(bool enable) { earlyZ_ = enable; }
  static void interpolateBarycentricSIMD(float *varsOut, const float *varsIn[3], size_t elemCnt, const glm::aligned_vec4 &bc);

 private:
  void processVertexShader();
  void processPrimitiveAssembly();
  void processClipping();
  void processPerspectiveDivide();
  void processViewportTransform();
  void processFaceCulling();
  void processRasterization();
  void processFragmentShader(const glm::vec4 &screenPos, bool frontFacing, void *varyings, ShaderProgramSoft *shader);
  void processPerSampleOperations(int x, int y, float depth, const glm::vec4 &color, int sample, bool skipDepthTest = false);
  bool processDepthTest(int x, int y, float depth, int sample, bool skipWrite);
  void processColorBlending(int x, int y, glm::vec4 &color, int sample);

  void processPointAssembly();
  void processLineAssembly();
  void processPolygonAssembly();

  void clippingPoint(PrimitiveHolder &point);
  void clippingLine(PrimitiveHolder &line, bool postVertexProcess = false);
  void clippingTriangle(PrimitiveHolder &triangle, std::vector<PrimitiveHolder> &appendPrimitives);

  void interpolateVertex(VertexHolder &out, const VertexHolder &v0, const VertexHolder &v1, float t);
  void interpolateLinear(float *varsOut, const float *varsIn[2], size_t elemCnt, float t);
  void interpolateBarycentric(float *varsOut, const float *varsIn[3], size_t elemCnt, const glm::aligned_vec4 &bc);

  void rasterizationPoint(const VertexHolder *v, float pointSize);
  void rasterizationLine(const VertexHolder *v0, const VertexHolder *v1, float lineWidth);
  void rasterizationPolygons(std::vector<PrimitiveHolder> &primitives);
  void rasterizationPolygonsPoint(std::vector<PrimitiveHolder> &primitives);
  void rasterizationPolygonsLine(std::vector<PrimitiveHolder> &primitives);
  void rasterizationPolygonsTriangle(std::vector<PrimitiveHolder> &primitives);
  void rasterizationTile(int tileIdx, int tileCols, int tileSize, int vpX, int vpY, int vpMaxX, int vpMaxY,
                         PixelQuadContext &quad);
  void shadePixelQuad(PixelQuadContext &quad);

  bool earlyZTest(PixelQuadContext &quad);
  void multiSampleResolve();

  void prepareThreadQuadContexts();

 private:
  inline RGBA *getFrameColor(int x, int y, int sample);
  inline float *getFrameDepth(int x, int y, int sample);
  inline void setFrameColor(int x, int y, const RGBA &color, int sample);

  size_t clippingNewVertex(size_t idx0, size_t idx1, float t, bool postVertexProcess = false);
  void vertexShaderImpl(VertexHolder &vertex);
  void perspectiveDivideImpl(VertexHolder &vertex);
  void viewportTransformImpl(VertexHolder &vertex);
  static int countFrustumClipMask(const glm::vec4 &clipPos);

 private:
  RendererCaps caps_{};
  Viewport viewport_{};
  PrimitiveType primitiveType_ = Primitive_TRIANGLE;
  FrameBufferSoft *fbo_ = nullptr;
  const RenderStates *renderState_ = nullptr;
  VertexArrayObjectSoft *vao_ = nullptr;
  ShaderProgramSoft *shaderProgram_ = nullptr;
  const ShaderResources *shaderResources_ = nullptr;

  std::shared_ptr<ImageBufferSoft<RGBA>> fboColor_ = nullptr;
  std::shared_ptr<ImageBufferSoft<float>> fboDepth_ = nullptr;

  std::vector<VertexHolder> vertexes_;
  std::vector<PrimitiveHolder> primitives_;

  std::shared_ptr<float> varyings_ = nullptr;
  size_t varyingsCap_ = 0;
  size_t varyingsCnt_ = 0;
  size_t varyingsAlignedCnt_ = 0;
  size_t varyingsAlignedSize_ = 0;

  bool earlyZ_ = true;
  int rasterSamples_ = 1;
  int rasterBlockSize_ = 32;

  ThreadPool threadPool_;
  int cachedThreadShaderId_ = -1;
  std::vector<PixelQuadContext> threadQuadCtx_;
  std::vector<TriangleBinData> binTriangles_;
  std::vector<std::vector<uint32_t>> tileBins_;
  std::vector<int> activeTiles_;
};

}
