/*
 * SoftGLRender
 * @author 	: keith@robot9.me
 *
 */

#pragma once

#include <cstdint>
#include <vector>
#include "Config.h"
#include "Render/OpenGL/OpenGLUtils.h"
#include "Render/Vulkan/RendererVulkan.h"
#include "Render/Vulkan/TextureVulkan.h"
#include "Render/Vulkan/VKGLInterop.h"
#include "Viewer.h"

namespace SoftGL {
namespace View {

#define CASE_CREATE_SHADER_VK(shading, source)                                \
  case shading:                                                               \
    return programVK->compileAndLinkFile(SHADER_GLSL_DIR + #source + ".vert", \
                                         SHADER_GLSL_DIR + #source + ".frag")

class ViewerVulkan : public Viewer {
 public:
  ViewerVulkan(Config &config, Camera &camera) : Viewer(config, camera) {}

  ~ViewerVulkan() override {
    releaseInteropOutput();
    Viewer::destroy();
  }

  void configRenderer() override {
    Viewer::configRenderer();

    if (VKGLInterop::isAvailable()) {
      auto prevTex = interopTex_.lock();
      if (prevTex && prevTex == texColorMain_) {
        bool wantMSAA = (config_.aaType == AAType_MSAA);
        if (prevTex->multiSample != wantMSAA || prevTex->width != width_ || prevTex->height != height_) {
          onBeforeRecreateMainTargets();
        } else if (auto *vkTex = dynamic_cast<TextureVulkan *>(prevTex.get())) {
          vkTex->getGLInterop().signalGLComplete();
        }
      }
    }
  }

  int swapBuffer() override {
    auto *vkTex = dynamic_cast<TextureVulkan *>(texColorMain_.get());
    if (!vkTex) {
      return outTexId_;
    }

    if (VKGLInterop::isAvailable()) {
      auto prevTex = interopTex_.lock();
      if (prevTex != texColorMain_) {
        releaseInteropOutput();
        interopTex_ = texColorMain_;
        interopOutTex_ = createGLTexture2D();
        GL_CHECK(glBindTexture(GL_TEXTURE_2D, interopOutTex_));
        vkTex->getGLInterop().setGLTexture2DStorage(interopOutTex_, 1, GL_RGBA8, vkTex->width, vkTex->height);
      }

      vkTex->getGLInterop().waitGLReady();
      return static_cast<int>(interopOutTex_);
    }

    size_t byteSize = static_cast<size_t>(vkTex->width) * vkTex->height * sizeof(RGBA);
    readbackScratch_.resize(byteSize);
    if (vkTex->readPixels(0, 0, readbackScratch_.data(), byteSize)) {
      GL_CHECK(glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(outTexId_)));
      GL_CHECK(glTexSubImage2D(GL_TEXTURE_2D,
                               0, 0, 0,
                               vkTex->width, vkTex->height,
                               GL_RGBA, GL_UNSIGNED_BYTE,
                               readbackScratch_.data()));
    }
    return outTexId_;
  }

  bool create(int width, int height, int outTexId) override {
    releaseInteropOutput();
    return Viewer::create(width, height, outTexId);
  }

  void destroy() override {
    releaseInteropOutput();
    Viewer::destroy();
  }

  std::shared_ptr<Renderer> createRenderer() override {
    auto renderer = std::make_shared<RendererVulkan>();
    if (!renderer->create()) {
      return nullptr;
    }
    return renderer;
  }

  void *getDevicePointer() override {
    auto *rendererVK = dynamic_cast<RendererVulkan *>(renderer_.get());
    if (!rendererVK || rendererVK->getVkCtx().instance() == VK_NULL_HANDLE) {
      return nullptr;
    }
    return (*((void **) (rendererVK->getVkCtx().instance())));  // RENDERDOC_DEVICEPOINTER_FROM_VKINSTANCE
  }

  bool loadShaders(ShaderProgram &program, ShadingModel shading) override {
    auto *programVK = dynamic_cast<ShaderProgramVulkan *>(&program);
    if (!programVK) {
      return false;
    }
    switch (shading) {
      CASE_CREATE_SHADER_VK(Shading_BaseColor, BasicGLSL);
      CASE_CREATE_SHADER_VK(Shading_BlinnPhong, BlinnPhongGLSL);
      CASE_CREATE_SHADER_VK(Shading_PBR, PbrGLSL);
      CASE_CREATE_SHADER_VK(Shading_Skybox, SkyboxGLSL);
      CASE_CREATE_SHADER_VK(Shading_IBL_Irradiance, IBLIrradianceGLSL);
      CASE_CREATE_SHADER_VK(Shading_IBL_Prefilter, IBLPrefilterGLSL);
      CASE_CREATE_SHADER_VK(Shading_FXAA, FxaaGLSL);
      default:
        break;
    }
    return false;
  }

 protected:
  void onBeforeRecreateMainTargets() override {
    releaseInteropOutput();
    Viewer::onBeforeRecreateMainTargets();
  }

 private:
  void releaseInteropOutput() {
    if (interopOutTex_ > 0) {
      if (glFinish) {
        glFinish();
      }
      if (glDeleteTextures) {
        GL_CHECK(glDeleteTextures(1, &interopOutTex_));
      }
      interopOutTex_ = 0;
    }
    interopTex_.reset();
  }

  static GLuint createGLTexture2D() {
    GLuint texture = 0;
    glGenTextures(1, &texture);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    return texture;
  }

 private:
  GLuint interopOutTex_ = 0;
  std::weak_ptr<Texture> interopTex_;
  std::vector<uint8_t> readbackScratch_;
};

}  // namespace View
}  // namespace SoftGL
