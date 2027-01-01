/*
 * SoftGLRender
 * @author 	: keith@robot9.me
 *
 */

#pragma once

#include <glad/glad.h>
#include "Config.h"
#include "Render/OpenGL/OpenGLUtils.h"
#include "Render/OpenGL/RendererOpenGL.h"
#include "Render/OpenGL/ShaderProgramOpenGL.h"
#include "Viewer.h"

namespace SoftGL {
namespace View {

#define CASE_CREATE_SHADER_GL(shading, source)                                \
  case shading:                                                               \
    return programGL->compileAndLinkFile(SHADER_GLSL_DIR + #source + ".vert", \
                                         SHADER_GLSL_DIR + #source + ".frag")

class ViewerOpenGL : public Viewer {
 public:
  ViewerOpenGL(Config &config, Camera &camera) : Viewer(config, camera) {}

  ~ViewerOpenGL() override {
    releaseBlitFbos();
    Viewer::destroy();
  }

  int swapBuffer() override {
    if (!texColorMain_) {
      return outTexId_;
    }
    int width = texColorMain_->width;
    int height = texColorMain_->height;

    if (texColorMain_->multiSample) {
      if (fbo_in_ == 0) {
        GL_CHECK(glGenFramebuffers(1, &fbo_in_));
      }
      if (fbo_out_ == 0) {
        GL_CHECK(glGenFramebuffers(1, &fbo_out_));
      }

      GL_CHECK(glBindFramebuffer(GL_FRAMEBUFFER, fbo_in_));
      GL_CHECK(glFramebufferTexture2D(GL_FRAMEBUFFER,
                                      GL_COLOR_ATTACHMENT0,
                                      GL_TEXTURE_2D_MULTISAMPLE,
                                      static_cast<GLuint>(texColorMain_->getId()),
                                      0));

      GL_CHECK(glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(outTexId_)));
      GL_CHECK(glBindFramebuffer(GL_FRAMEBUFFER, fbo_out_));
      GL_CHECK(glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                                      static_cast<GLuint>(outTexId_), 0));

      GL_CHECK(glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo_in_));
      GL_CHECK(glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fbo_out_));

      GL_CHECK(glBlitFramebuffer(0, 0, width, height,
                                 0, 0, width, height,
                                 GL_COLOR_BUFFER_BIT,
                                 GL_NEAREST));
      GL_CHECK(glBindFramebuffer(GL_FRAMEBUFFER, 0));
      return outTexId_;
    }

    return texColorMain_->getId();
  }

  void destroy() override {
    releaseBlitFbos();
    Viewer::destroy();
  }

  std::shared_ptr<Renderer> createRenderer() override {
    auto renderer = std::make_shared<RendererOpenGL>();
    if (!renderer->create()) {
      return nullptr;
    }
    return renderer;
  }

  bool loadShaders(ShaderProgram &program, ShadingModel shading) override {
    auto *programGL = dynamic_cast<ShaderProgramOpenGL *>(&program);
    if (!programGL) {
      return false;
    }
    switch (shading) {
      CASE_CREATE_SHADER_GL(Shading_BaseColor, BasicGLSL);
      CASE_CREATE_SHADER_GL(Shading_BlinnPhong, BlinnPhongGLSL);
      CASE_CREATE_SHADER_GL(Shading_PBR, PbrGLSL);
      CASE_CREATE_SHADER_GL(Shading_Skybox, SkyboxGLSL);
      CASE_CREATE_SHADER_GL(Shading_IBL_Irradiance, IBLIrradianceGLSL);
      CASE_CREATE_SHADER_GL(Shading_IBL_Prefilter, IBLPrefilterGLSL);
      CASE_CREATE_SHADER_GL(Shading_FXAA, FxaaGLSL);
      default:
        break;
    }
    return false;
  }

 private:
  void releaseBlitFbos() {
    if (fbo_in_ != 0) {
      if (glDeleteFramebuffers) {
        GL_CHECK(glDeleteFramebuffers(1, &fbo_in_));
      }
      fbo_in_ = 0;
    }
    if (fbo_out_ != 0) {
      if (glDeleteFramebuffers) {
        GL_CHECK(glDeleteFramebuffers(1, &fbo_out_));
      }
      fbo_out_ = 0;
    }
  }

 private:
  GLuint fbo_in_ = 0;
  GLuint fbo_out_ = 0;
};

}  // namespace View
}  // namespace SoftGL
