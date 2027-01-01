/*
 * SoftGLRender Functional Test - Offscreen Viewer Helpers
 */

#pragma once

#include <memory>
#include <string>

#include <glad/glad.h>
#include <GLFW/glfw3.h>

#include "Base/Buffer.h"
#include "Base/Logger.h"
#include "Viewer/ViewerOpenGL.h"
#include "Viewer/ViewerSoftware.h"
#include "Viewer/ViewerVulkan.h"

namespace SoftGL {
namespace Test {

class IOffscreenViewer {
 public:
  virtual ~IOffscreenViewer() = default;

  virtual bool create(int width, int height) = 0;
  virtual void resize(int width, int height) = 0;
  virtual void configRenderer() = 0;
  virtual void drawFrame(View::DemoScene &scene) = 0;
  virtual void waitRenderIdle() = 0;
  virtual void resetReverseZ() = 0;
  virtual void destroy() = 0;
  virtual View::ViewerGpuCacheStats getGpuCacheStats() const = 0;

  virtual std::shared_ptr<Buffer<RGBA>> readColorBuffer() = 0;
  virtual bool dumpDepthBuffer(const std::string &path) = 0;
  virtual bool dumpShadowMap(const std::string &path) = 0;
};

// Shared readback helpers powered directly by the unified Texture::readPixels / dumpImage API
inline std::shared_ptr<Buffer<RGBA>> readColorTextureToBuffer(const std::shared_ptr<Texture> &tex) {
  if (!tex) {
    return nullptr;
  }
  auto out = Buffer<RGBA>::makeDefault(static_cast<size_t>(tex->width), static_cast<size_t>(tex->height));
  if (!tex->readPixels(0, 0, out->getRawDataPtr(), out->getRawDataBytesSize())) {
    return nullptr;
  }
  return out;
}

class OffscreenViewerSoftware : public View::ViewerSoftware, public IOffscreenViewer {
 public:
  OffscreenViewerSoftware(View::Config &config, View::Camera &camera)
      : View::ViewerSoftware(config, camera) {}

  bool create(int width, int height) override { return View::Viewer::create(width, height, 0); }
  void resize(int width, int height) override { View::Viewer::resize(width, height); }
  void configRenderer() override { View::Viewer::configRenderer(); }
  void drawFrame(View::DemoScene &scene) override { View::Viewer::drawFrame(scene); }
  void waitRenderIdle() override { View::Viewer::waitRenderIdle(); }
  void resetReverseZ() override { View::Viewer::resetReverseZ(); }
  void destroy() override { View::ViewerSoftware::destroy(); }
  View::ViewerGpuCacheStats getGpuCacheStats() const override { return View::Viewer::getGpuCacheStats(); }
  int swapBuffer() override { return 0; }

  std::shared_ptr<Buffer<RGBA>> readColorBuffer() override {
    return readColorTextureToBuffer(texColorMain_);
  }

  bool dumpDepthBuffer(const std::string &path) override {
    if (!texDepthMain_) return false;
    texDepthMain_->dumpImage(path.c_str(), 0, 0);
    return true;
  }

  bool dumpShadowMap(const std::string &path) override {
    if (!texDepthShadow_) return false;
    texDepthShadow_->dumpImage(path.c_str(), 0, 0);
    return true;
  }
};

class HeadlessGLContext {
 public:
  HeadlessGLContext() = default;
  ~HeadlessGLContext() { destroy(); }

  bool init(int /*width*/, int /*height*/) {
    if (!glfwInit()) {
      LOGE("HeadlessGLContext: glfwInit failed");
      return false;
    }
    glfwInitialized_ = true;

    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
#ifdef __APPLE__
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE);
#endif

    window_ = glfwCreateWindow(1, 1, "SoftGLOffscreen", nullptr, nullptr);
    if (!window_) {
      LOGE("HeadlessGLContext: glfwCreateWindow failed");
      destroy();
      return false;
    }

    glfwMakeContextCurrent(window_);
    if (!gladLoadGLLoader((GLADloadproc) glfwGetProcAddress)) {
      LOGE("HeadlessGLContext: gladLoadGLLoader failed");
      destroy();
      return false;
    }
    return true;
  }

  void destroy() {
    if (window_ != nullptr) {
      glfwDestroyWindow(window_);
      window_ = nullptr;
    }
    if (glfwInitialized_) {
      glfwTerminate();
      glfwInitialized_ = false;
    }
  }

 private:
  bool glfwInitialized_ = false;
  GLFWwindow *window_ = nullptr;
};

class OffscreenViewerOpenGL : public View::ViewerOpenGL, public IOffscreenViewer {
 public:
  OffscreenViewerOpenGL(View::Config &config, View::Camera &camera, std::string shaderDir)
      : View::ViewerOpenGL(config, camera), shaderDir_(std::move(shaderDir)) {}

  bool create(int width, int height) override { return View::Viewer::create(width, height, 0); }
  void resize(int width, int height) override { View::Viewer::resize(width, height); }
  void configRenderer() override { View::Viewer::configRenderer(); }
  void drawFrame(View::DemoScene &scene) override { View::Viewer::drawFrame(scene); }
  void waitRenderIdle() override { View::Viewer::waitRenderIdle(); }
  void resetReverseZ() override { View::Viewer::resetReverseZ(); }
  void destroy() override { View::ViewerOpenGL::destroy(); }
  View::ViewerGpuCacheStats getGpuCacheStats() const override { return View::Viewer::getGpuCacheStats(); }

  bool loadShaders(ShaderProgram &program, View::ShadingModel shading) override {
    auto *programGL = dynamic_cast<ShaderProgramOpenGL *>(&program);
    if (!programGL) return false;
    switch (shading) {
      case View::Shading_BaseColor:
        return programGL->compileAndLinkFile(shaderDir_ + "BasicGLSL.vert", shaderDir_ + "BasicGLSL.frag");
      case View::Shading_BlinnPhong:
        return programGL->compileAndLinkFile(shaderDir_ + "BlinnPhongGLSL.vert", shaderDir_ + "BlinnPhongGLSL.frag");
      case View::Shading_PBR:
        return programGL->compileAndLinkFile(shaderDir_ + "PbrGLSL.vert", shaderDir_ + "PbrGLSL.frag");
      case View::Shading_Skybox:
        return programGL->compileAndLinkFile(shaderDir_ + "SkyboxGLSL.vert", shaderDir_ + "SkyboxGLSL.frag");
      case View::Shading_IBL_Irradiance:
        return programGL->compileAndLinkFile(shaderDir_ + "IBLIrradianceGLSL.vert", shaderDir_ + "IBLIrradianceGLSL.frag");
      case View::Shading_IBL_Prefilter:
        return programGL->compileAndLinkFile(shaderDir_ + "IBLPrefilterGLSL.vert", shaderDir_ + "IBLPrefilterGLSL.frag");
      case View::Shading_FXAA:
        return programGL->compileAndLinkFile(shaderDir_ + "FxaaGLSL.vert", shaderDir_ + "FxaaGLSL.frag");
      default:
        break;
    }
    return false;
  }

  std::shared_ptr<Buffer<RGBA>> readColorBuffer() override {
    return readColorTextureToBuffer(texColorMain_);
  }

  bool dumpDepthBuffer(const std::string &path) override {
    if (!texDepthMain_ || texDepthMain_->multiSample) return false;
    texDepthMain_->dumpImage(path.c_str(), 0, 0);
    return true;
  }

  bool dumpShadowMap(const std::string &path) override {
    if (!texDepthShadow_) return false;
    texDepthShadow_->dumpImage(path.c_str(), 0, 0);
    return true;
  }

 private:
  std::string shaderDir_;
};

class OffscreenViewerVulkan : public View::ViewerVulkan, public IOffscreenViewer {
 public:
  OffscreenViewerVulkan(View::Config &config, View::Camera &camera, std::string shaderDir)
      : View::ViewerVulkan(config, camera), shaderDir_(std::move(shaderDir)) {}

  bool create(int width, int height) override { return View::ViewerVulkan::create(width, height, 0); }
  void resize(int width, int height) override { View::Viewer::resize(width, height); }
  void configRenderer() override { View::Viewer::configRenderer(); }
  void drawFrame(View::DemoScene &scene) override { View::Viewer::drawFrame(scene); }
  void waitRenderIdle() override { View::Viewer::waitRenderIdle(); }
  void resetReverseZ() override { View::Viewer::resetReverseZ(); }
  void destroy() override { View::ViewerVulkan::destroy(); }
  View::ViewerGpuCacheStats getGpuCacheStats() const override { return View::Viewer::getGpuCacheStats(); }
  int swapBuffer() override { return 0; }

  bool loadShaders(ShaderProgram &program, View::ShadingModel shading) override {
    auto *programVK = dynamic_cast<ShaderProgramVulkan *>(&program);
    if (!programVK) return false;
    switch (shading) {
      case View::Shading_BaseColor:
        return programVK->compileAndLinkFile(shaderDir_ + "BasicGLSL.vert", shaderDir_ + "BasicGLSL.frag");
      case View::Shading_BlinnPhong:
        return programVK->compileAndLinkFile(shaderDir_ + "BlinnPhongGLSL.vert", shaderDir_ + "BlinnPhongGLSL.frag");
      case View::Shading_PBR:
        return programVK->compileAndLinkFile(shaderDir_ + "PbrGLSL.vert", shaderDir_ + "PbrGLSL.frag");
      case View::Shading_Skybox:
        return programVK->compileAndLinkFile(shaderDir_ + "SkyboxGLSL.vert", shaderDir_ + "SkyboxGLSL.frag");
      case View::Shading_IBL_Irradiance:
        return programVK->compileAndLinkFile(shaderDir_ + "IBLIrradianceGLSL.vert", shaderDir_ + "IBLIrradianceGLSL.frag");
      case View::Shading_IBL_Prefilter:
        return programVK->compileAndLinkFile(shaderDir_ + "IBLPrefilterGLSL.vert", shaderDir_ + "IBLPrefilterGLSL.frag");
      case View::Shading_FXAA:
        return programVK->compileAndLinkFile(shaderDir_ + "FxaaGLSL.vert", shaderDir_ + "FxaaGLSL.frag");
      default:
        break;
    }
    return false;
  }

  std::shared_ptr<Buffer<RGBA>> readColorBuffer() override {
    waitRenderIdle();
    return readColorTextureToBuffer(texColorMain_);
  }

  bool dumpDepthBuffer(const std::string &path) override {
    if (!texDepthMain_ || texDepthMain_->multiSample) return false;
    waitRenderIdle();
    texDepthMain_->dumpImage(path.c_str(), 0, 0);
    return true;
  }

  bool dumpShadowMap(const std::string &path) override {
    if (!texDepthShadow_) return false;
    waitRenderIdle();
    texDepthShadow_->dumpImage(path.c_str(), 0, 0);
    return true;
  }

 private:
  std::string shaderDir_;
};

}  // namespace Test
}  // namespace SoftGL
