/*
 * SoftGLRender Functional Test - Offscreen Viewer Helpers
 */

#pragma once

#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include <glad/glad.h>
#include <GLFW/glfw3.h>

#include "Base/Buffer.h"
#include "Base/ImageUtils.h"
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
  virtual void configRenderer() = 0;
  virtual void drawFrame(View::DemoScene &scene) = 0;
  virtual void waitRenderIdle() = 0;
  virtual void resetReverseZ() = 0;
  virtual void destroy() = 0;

  virtual std::shared_ptr<Buffer<RGBA>> readColorBuffer() = 0;
  virtual bool dumpDepthBuffer(const std::string &path) = 0;
  virtual bool dumpShadowMap(const std::string &path) = 0;
};

class OffscreenViewerSoftware : public View::ViewerSoftware, public IOffscreenViewer {
 public:
  OffscreenViewerSoftware(View::Config &config, View::Camera &camera)
      : View::ViewerSoftware(config, camera) {}

  bool create(int width, int height) override {
    return View::Viewer::create(width, height, 0);
  }

  void configRenderer() override {
    View::ViewerSoftware::configRenderer();
  }

  void drawFrame(View::DemoScene &scene) override {
    View::Viewer::drawFrame(scene);
  }

  void waitRenderIdle() override {
    View::Viewer::waitRenderIdle();
  }

  void resetReverseZ() override {
    View::Viewer::resetReverseZ();
  }

  void destroy() override {
    View::ViewerSoftware::destroy();
  }

  int swapBuffer() override {
    // Headless software path: do not touch OpenGL.
    return 0;
  }

  std::shared_ptr<Buffer<RGBA>> readColorBuffer() override {
    if (!texColorMain_) {
      return nullptr;
    }
    auto *texOut = dynamic_cast<TextureSoft<RGBA> *>(texColorMain_.get());
    if (!texOut || texOut->getImage().empty()) {
      return nullptr;
    }

    auto &imgBuf = texOut->getImage().getBuffer();
    if (!imgBuf) {
      return nullptr;
    }

    auto out = Buffer<RGBA>::makeDefault(imgBuf->width, imgBuf->height);
    if (imgBuf->buffer) {
      std::memcpy(out->getRawDataPtr(), imgBuf->buffer->getRawDataPtr(), out->getRawDataBytesSize());
      return out;
    }

    if (imgBuf->multiSample && imgBuf->bufferMs4x) {
      auto *src = imgBuf->bufferMs4x->getRawDataPtr();
      auto *dst = out->getRawDataPtr();
      size_t count = static_cast<size_t>(imgBuf->width) * static_cast<size_t>(imgBuf->height);
      for (size_t i = 0; i < count; i++) {
        glm::vec4 acc(0.f);
        for (int s = 0; s < imgBuf->sampleCnt; s++) {
          acc += static_cast<glm::vec4>(src[i][s]);
        }
        acc /= static_cast<float>(imgBuf->sampleCnt);
        dst[i] = RGBA(acc);
      }
      return out;
    }

    return nullptr;
  }

  bool dumpDepthBuffer(const std::string &path) override {
    if (!texDepthMain_) {
      return false;
    }
    auto *texDepth = dynamic_cast<TextureSoft<float> *>(texDepthMain_.get());
    if (!texDepth || texDepth->getImage().empty()) {
      return false;
    }
    auto &imgBuf = texDepth->getImage().getBuffer();
    if (!imgBuf) {
      return false;
    }

    int w = imgBuf->width;
    int h = imgBuf->height;
    std::vector<float> depthData(static_cast<size_t>(w) * static_cast<size_t>(h), 1.f);
    if (!imgBuf->multiSample && imgBuf->buffer) {
      std::memcpy(depthData.data(), imgBuf->buffer->getRawDataPtr(), depthData.size() * sizeof(float));
    } else if (imgBuf->multiSample && imgBuf->bufferMs4x) {
      auto *src = imgBuf->bufferMs4x->getRawDataPtr();
      for (size_t i = 0; i < depthData.size(); i++) {
        float acc = 0.f;
        for (int s = 0; s < imgBuf->sampleCnt; s++) {
          acc += (&src[i].x)[s];
        }
        depthData[i] = acc / static_cast<float>(imgBuf->sampleCnt);
      }
    } else {
      return false;
    }

    std::vector<RGBA> rgba(static_cast<size_t>(w) * static_cast<size_t>(h));
    ImageUtils::convertFloatImage(rgba.data(), depthData.data(), static_cast<uint32_t>(w), static_cast<uint32_t>(h));
    ImageUtils::writeImage(path.c_str(), w, h, 4, rgba.data(), w * 4, true);
    return true;
  }

  bool dumpShadowMap(const std::string &path) override {
    if (!texDepthShadow_) {
      return false;
    }
    texDepthShadow_->dumpImage(path.c_str(), 0, 0);
    return true;
  }
};

class HeadlessGLContext {
 public:
  HeadlessGLContext() = default;
  ~HeadlessGLContext() {
    destroy();
  }

  bool init(int width, int height) {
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

    glGenTextures(1, &resolveTex_);
    glBindTexture(GL_TEXTURE_2D, resolveTex_);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glBindTexture(GL_TEXTURE_2D, 0);

    return true;
  }

  void destroy() {
    if (resolveTex_ != 0) {
      glDeleteTextures(1, &resolveTex_);
      resolveTex_ = 0;
    }
    if (window_ != nullptr) {
      glfwDestroyWindow(window_);
      window_ = nullptr;
    }
    if (glfwInitialized_) {
      glfwTerminate();
      glfwInitialized_ = false;
    }
  }

  GLuint resolveTexId() const { return resolveTex_; }

 private:
  bool glfwInitialized_ = false;
  GLFWwindow *window_ = nullptr;
  GLuint resolveTex_ = 0;
};

class OffscreenViewerOpenGL : public View::ViewerOpenGL, public IOffscreenViewer {
 public:
  OffscreenViewerOpenGL(View::Config &config, View::Camera &camera, std::string shaderDir)
      : View::ViewerOpenGL(config, camera), shaderDir_(std::move(shaderDir)) {}

  bool create(int width, int height) override {
    if (resolveTex_ != 0) {
      glDeleteTextures(1, &resolveTex_);
      resolveTex_ = 0;
    }
    glGenTextures(1, &resolveTex_);
    glBindTexture(GL_TEXTURE_2D, resolveTex_);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glBindTexture(GL_TEXTURE_2D, 0);

    return View::Viewer::create(width, height, static_cast<int>(resolveTex_));
  }

  void configRenderer() override {
    View::ViewerOpenGL::configRenderer();
  }

  void drawFrame(View::DemoScene &scene) override {
    View::Viewer::drawFrame(scene);
  }

  void waitRenderIdle() override {
    View::Viewer::waitRenderIdle();
  }

  void resetReverseZ() override {
    View::Viewer::resetReverseZ();
  }

  void destroy() override {
    View::ViewerOpenGL::destroy();
    if (resolveTex_ != 0) {
      glDeleteTextures(1, &resolveTex_);
      resolveTex_ = 0;
    }
  }

  bool loadShaders(ShaderProgram &program, View::ShadingModel shading) override {
    auto *programGL = dynamic_cast<ShaderProgramOpenGL *>(&program);
    if (!programGL) {
      return false;
    }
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
    if (!texColorMain_) {
      return nullptr;
    }
    int resolvedTexId = swapBuffer();
    if (resolvedTexId <= 0) {
      return nullptr;
    }

    GLuint readFbo = 0;
    glGenFramebuffers(1, &readFbo);
    glBindFramebuffer(GL_FRAMEBUFFER, readFbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, static_cast<GLuint>(resolvedTexId), 0);

    auto out = Buffer<RGBA>::makeDefault(width_, height_);
    glReadPixels(0, 0, width_, height_, GL_RGBA, GL_UNSIGNED_BYTE, out->getRawDataPtr());

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &readFbo);
    return out;
  }

  bool dumpDepthBuffer(const std::string &path) override {
    if (!texDepthMain_ || texDepthMain_->multiSample) {
      return false;
    }
    texDepthMain_->dumpImage(path.c_str(), 0, 0);
    return true;
  }

  bool dumpShadowMap(const std::string &path) override {
    if (!texDepthShadow_) {
      return false;
    }
    texDepthShadow_->dumpImage(path.c_str(), 0, 0);
    return true;
  }

 private:
  std::string shaderDir_;
  GLuint resolveTex_ = 0;
};

class OffscreenViewerVulkan : public View::ViewerVulkan, public IOffscreenViewer {
 public:
  OffscreenViewerVulkan(View::Config &config, View::Camera &camera, std::string shaderDir)
      : View::ViewerVulkan(config, camera), shaderDir_(std::move(shaderDir)) {}

  bool create(int width, int height) override {
    return View::ViewerVulkan::create(width, height, 0);
  }

  void configRenderer() override {
    camera_->setReverseZ(config_.reverseZ);
    cameraDepth_->setReverseZ(config_.reverseZ);
  }

  void drawFrame(View::DemoScene &scene) override {
    View::Viewer::drawFrame(scene);
  }

  void waitRenderIdle() override {
    View::Viewer::waitRenderIdle();
  }

  void resetReverseZ() override {
    View::Viewer::resetReverseZ();
  }

  void destroy() override {
    View::ViewerVulkan::destroy();
  }

  int swapBuffer() override {
    return 0;
  }

  bool loadShaders(ShaderProgram &program, View::ShadingModel shading) override {
    auto *programVK = dynamic_cast<ShaderProgramVulkan *>(&program);
    if (!programVK) {
      return false;
    }
    switch (shading) {
      case View::Shading_BaseColor:
        return programVK->compileAndLinkGLSLFile(shaderDir_ + "BasicGLSL.vert", shaderDir_ + "BasicGLSL.frag");
      case View::Shading_BlinnPhong:
        return programVK->compileAndLinkGLSLFile(shaderDir_ + "BlinnPhongGLSL.vert", shaderDir_ + "BlinnPhongGLSL.frag");
      case View::Shading_PBR:
        return programVK->compileAndLinkGLSLFile(shaderDir_ + "PbrGLSL.vert", shaderDir_ + "PbrGLSL.frag");
      case View::Shading_Skybox:
        return programVK->compileAndLinkGLSLFile(shaderDir_ + "SkyboxGLSL.vert", shaderDir_ + "SkyboxGLSL.frag");
      case View::Shading_IBL_Irradiance:
        return programVK->compileAndLinkGLSLFile(shaderDir_ + "IBLIrradianceGLSL.vert", shaderDir_ + "IBLIrradianceGLSL.frag");
      case View::Shading_IBL_Prefilter:
        return programVK->compileAndLinkGLSLFile(shaderDir_ + "IBLPrefilterGLSL.vert", shaderDir_ + "IBLPrefilterGLSL.frag");
      case View::Shading_FXAA:
        return programVK->compileAndLinkGLSLFile(shaderDir_ + "FxaaGLSL.vert", shaderDir_ + "FxaaGLSL.frag");
      default:
        break;
    }
    return false;
  }

  std::shared_ptr<Buffer<RGBA>> readColorBuffer() override {
    if (!texColorMain_) {
      return nullptr;
    }
    waitRenderIdle();
    auto *vkTex = dynamic_cast<TextureVulkan *>(texColorMain_.get());
    if (!vkTex) {
      return nullptr;
    }

    std::shared_ptr<Buffer<RGBA>> out;
    vkTex->readPixels(0, 0, [&](uint8_t *buffer, uint32_t w, uint32_t h, uint32_t rowStride) {
      out = Buffer<RGBA>::makeDefault(w, h);
      uint8_t *dst = reinterpret_cast<uint8_t *>(out->getRawDataPtr());
      uint32_t rowBytes = w * sizeof(RGBA);
      for (uint32_t y = 0; y < h; y++) {
        std::memcpy(dst + y * rowBytes, buffer + y * rowStride, rowBytes);
      }
    });
    return out;
  }

  bool dumpDepthBuffer(const std::string &path) override {
    if (!texDepthMain_ || texDepthMain_->multiSample) {
      return false;
    }
    waitRenderIdle();
    auto *vkTex = dynamic_cast<TextureVulkan *>(texDepthMain_.get());
    if (!vkTex) {
      return false;
    }
    bool ok = false;
    vkTex->readPixels(0, 0, [&](uint8_t *buffer, uint32_t w, uint32_t h, uint32_t rowStride) {
      std::vector<float> depth(static_cast<size_t>(w) * static_cast<size_t>(h));
      for (uint32_t y = 0; y < h; y++) {
        std::memcpy(depth.data() + y * w, buffer + y * rowStride, w * sizeof(float));
      }
      std::vector<RGBA> rgba(static_cast<size_t>(w) * static_cast<size_t>(h));
      ImageUtils::convertFloatImage(rgba.data(), depth.data(), w, h);
      ImageUtils::writeImage(path.c_str(), static_cast<int>(w), static_cast<int>(h), 4, rgba.data(), static_cast<int>(w) * 4, true);
      ok = true;
    });
    return ok;
  }

  bool dumpShadowMap(const std::string &path) override {
    if (!texDepthShadow_) {
      return false;
    }
    waitRenderIdle();
    auto *vkTex = dynamic_cast<TextureVulkan *>(texDepthShadow_.get());
    if (!vkTex) {
      return false;
    }
    bool ok = false;
    vkTex->readPixels(0, 0, [&](uint8_t *buffer, uint32_t w, uint32_t h, uint32_t rowStride) {
      std::vector<float> depth(static_cast<size_t>(w) * static_cast<size_t>(h));
      for (uint32_t y = 0; y < h; y++) {
        std::memcpy(depth.data() + y * w, buffer + y * rowStride, w * sizeof(float));
      }
      std::vector<RGBA> rgba(static_cast<size_t>(w) * static_cast<size_t>(h));
      ImageUtils::convertFloatImage(rgba.data(), depth.data(), w, h);
      ImageUtils::writeImage(path.c_str(), static_cast<int>(w), static_cast<int>(h), 4, rgba.data(), static_cast<int>(w) * 4, true);
      ok = true;
    });
    return ok;
  }

 private:
  std::string shaderDir_;
};

}  // namespace Test
}  // namespace SoftGL
