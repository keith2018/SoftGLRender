/*
 * SoftGLRender
 * @author 	: keith@robot9.me
 *
 */

#pragma once

#include <functional>
#include <memory>
#include "Render/Renderer.h"
#include "Model.h"

namespace SoftGL {
namespace View {

class QuadFilter {
 public:
  QuadFilter(int width, int height, const std::shared_ptr<Renderer> &renderer,
             const std::function<bool(ShaderProgram &program)> &shaderFunc);

  void setTextures(std::shared_ptr<Texture> &texIn, std::shared_ptr<Texture> &texOut);

  void draw();

 private:
  int width_ = 0;
  int height_ = 0;
  bool initReady_ = false;

  std::shared_ptr<Renderer> renderer_;
  std::shared_ptr<FrameBuffer> fbo_;
  std::shared_ptr<VertexArrayObject> vao_;
  std::shared_ptr<ShaderProgram> shaderProgram_;
  std::shared_ptr<ShaderResources> shaderResources_;
  std::shared_ptr<PipelineStates> pipelineStates_;

  UniformsQuadFilter uniformFilter_{};
  std::shared_ptr<UniformBlock> uniformBlockFilter_;
  std::shared_ptr<UniformSampler> uniformTexIn_;
};

}  // namespace View
}  // namespace SoftGL
