/*
 * SoftGLRender
 * @author 	: keith@robot9.me
 *
 */

#include "QuadFilter.h"
#include "Base/Logger.h"

namespace SoftGL {
namespace View {

QuadFilter::QuadFilter(int width, int height, const std::shared_ptr<Renderer> &renderer,
                       const std::function<bool(ShaderProgram &program)> &shaderFunc) {
  if (!renderer) {
    LOGE("QuadFilter error: renderer nullptr");
    return;
  }
  width_ = width;
  height_ = height;
  renderer_ = renderer;

  // Build fullscreen quad geometry transiently
  MeshData quadMesh;
  quadMesh.primitiveType = Primitive_TRIANGLE;
  quadMesh.primitiveCnt = 2;
  quadMesh.vertexes.push_back({{1.f, -1.f, 0.f}, {1.f, 0.f}});
  quadMesh.vertexes.push_back({{-1.f, -1.f, 0.f}, {0.f, 0.f}});
  quadMesh.vertexes.push_back({{1.f, 1.f, 0.f}, {1.f, 1.f}});
  quadMesh.vertexes.push_back({{-1.f, 1.f, 0.f}, {0.f, 1.f}});
  quadMesh.indices = {0, 1, 2, 1, 2, 3};

  fbo_ = renderer_->createFrameBuffer(false);
  vao_ = renderer_->createVertexArrayObject(quadMesh.makeVertexArray());

  auto program = renderer_->createShaderProgram();
  if (!shaderFunc(*program)) {
    LOGE("QuadFilter: create shader program failed");
    return;
  }
  shaderProgram_ = program;
  shaderResources_ = std::make_shared<ShaderResources>();

  // Uniforms
  MaterialTexType texType = MaterialTexType_QUAD_FILTER;
  const char *samplerName = Material::samplerName(texType);
  TextureDesc texDesc{};
  texDesc.width = width_;
  texDesc.height = height_;
  texDesc.type = TextureType_2D;
  texDesc.format = TextureFormat_RGBA8;
  texDesc.usage = TextureUsage_AttachmentColor;
  texDesc.useMipmaps = false;
  texDesc.multiSample = false;
  uniformTexIn_ = renderer_->createUniformSampler(samplerName, texDesc);
  shaderResources_->samplers[texType] = uniformTexIn_;

  uniformBlockFilter_ = renderer_->createUniformBlock("UniformsQuadFilter", sizeof(UniformsQuadFilter));
  uniformBlockFilter_->setData(&uniformFilter_, sizeof(UniformsQuadFilter));
  shaderResources_->blocks[UniformBlock_QuadFilter] = uniformBlockFilter_;

  pipelineStates_ = renderer_->createPipelineStates({});
  initReady_ = true;
}

void QuadFilter::setTextures(std::shared_ptr<Texture> &texIn, std::shared_ptr<Texture> &texOut) {
  if (!initReady_ || !texIn || !texOut) {
    return;
  }
  if (width_ != texIn->width || height_ != texIn->height) {
    LOGE("setTextures failed, texIn size not match");
    return;
  }
  if (width_ != texOut->width || height_ != texOut->height) {
    LOGE("setTextures failed, texOut size not match");
    return;
  }

  uniformFilter_.u_screenSize = glm::vec2(width_, height_);
  uniformBlockFilter_->setData(&uniformFilter_, sizeof(UniformsQuadFilter));

  uniformTexIn_->setTexture(texIn);
  fbo_->setColorAttachment(texOut, 0);
}

void QuadFilter::draw() {
  if (!initReady_) {
    return;
  }
  ClearStates clearStates{};
  clearStates.colorFlag = true;

  renderer_->beginRenderPass(fbo_, clearStates);
  renderer_->setViewPort(0, 0, width_, height_);
  renderer_->setVertexArrayObject(vao_);
  renderer_->setShaderProgram(shaderProgram_);
  renderer_->setShaderResources(shaderResources_);
  renderer_->setPipelineStates(pipelineStates_);
  renderer_->draw();
  renderer_->endRenderPass();
}

}  // namespace View
}  // namespace SoftGL
