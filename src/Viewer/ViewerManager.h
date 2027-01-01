/*
 * SoftGLRender
 * @author 	: keith@robot9.me
 *
 */

#pragma once

#include <memory>
#include "Base/Logger.h"
#include "Camera.h"
#include "ConfigPanel.h"
#include "ModelLoader.h"
#include "OrbitController.h"
#include "RenderDebug.h"
#include "ViewerOpenGL.h"
#include "ViewerSoftware.h"
#include "ViewerVulkan.h"

namespace SoftGL {
namespace View {

#define RENDER_TYPE_NONE (-1)

class ViewerManager {
 public:
  ~ViewerManager() {
    destroy();
  }

  bool create(void *window, int width, int height, int outTexId) {
    window_ = window;
    width_ = width;
    height_ = height;
    outTexId_ = outTexId;

    // camera
    camera_ = std::make_shared<Camera>();
    camera_->setPerspective(glm::radians(CAMERA_FOV),
                            static_cast<float>(width) / static_cast<float>(height),
                            CAMERA_NEAR, CAMERA_FAR);

    // orbit controller
    orbitController_ = std::make_shared<SmoothOrbitController>(std::make_shared<OrbitController>(*camera_));

    // config
    config_ = std::make_shared<Config>();
    configPanel_ = std::make_shared<ConfigPanel>(*config_);

    // model loader (pure CPU assets, independent of active backend)
    modelLoader_ = std::make_shared<ModelLoader>(*config_);

    // setup config panel actions callback
    setupConfigPanelActions();

    // init config
    if (!configPanel_->init(window, width, height)) {
      return false;
    }

    const bool vulkanAvailable = RendererVulkan::isAvailable();
    configPanel_->setVulkanAvailable(vulkanAvailable);
    if (!vulkanAvailable) {
      LOGW("Vulkan renderer unavailable, disable Vulkan backend switch");
      if (config_->rendererType == Renderer_Vulkan) {
        config_->rendererType = Renderer_SOFT;
      }
    }
    return true;
  }

  void setupConfigPanelActions() {
    configPanel_->setResetCameraFunc([&]() -> void {
      orbitController_->reset();
    });
    configPanel_->setResetMipmapsFunc([&]() -> void {
      // Viewer detects config_.mipmaps change automatically on next drawFrame()
    });
    configPanel_->setResetReverseZFunc([&]() -> void {
      if (viewer_) {
        viewer_->resetReverseZ();
      }
    });
    configPanel_->setReloadModelFunc([&](const std::string &path) -> bool {
      waitRenderIdle();
      return modelLoader_->loadModel(path);
    });
    configPanel_->setReloadSkyboxFunc([&](const std::string &path) -> bool {
      waitRenderIdle();
      return modelLoader_->loadSkybox(path);
    });
    configPanel_->setFrameDumpFunc([&]() -> void {
      dumpFrame_ = true;
    });
    configPanel_->setUpdateLightFunc([&](glm::vec3 &position, glm::vec3 &color) -> void {
      auto &scene = modelLoader_->getScene();
      if (!scene.pointLight.vertexes.empty() && scene.pointLight.vertexes[0].a_position != position) {
        scene.pointLight.vertexes[0].a_position = position;
        scene.pointLight.markVertexesDirty();
      }
      if (scene.pointLight.material) {
        scene.pointLight.material->baseColor = glm::vec4(color, 1.f);
      }
    });
  }

  int drawFrame() {
    orbitController_->update();
    camera_->update();
    configPanel_->update();

    config_->triangleCount_ = modelLoader_->getModelPrimitiveCnt();

    // Single-active-backend lifecycle: destroy old backend completely before creating the new one
    if (rendererType_ != config_->rendererType || !viewer_) {
      switchBackend(config_->rendererType);
      if (!viewer_) {
        return outTexId_;
      }
    }

    viewer_->configRenderer();
    if (dumpFrame_) {
      RenderDebugger::startFrameCapture(viewer_->getDevicePointer());
    }
    viewer_->drawFrame(modelLoader_->getScene());
    if (dumpFrame_) {
      dumpFrame_ = false;
      RenderDebugger::endFrameCapture(viewer_->getDevicePointer());
    }
    return viewer_->swapBuffer();
  }

  inline void destroy() {
    destroyActiveViewer();
  }

  inline void waitRenderIdle() {
    if (viewer_) {
      viewer_->waitRenderIdle();
    }
  }

  inline void drawPanel() {
    if (showConfigPanel_) {
      configPanel_->onDraw();
    }
  }

  inline void togglePanelState() {
    showConfigPanel_ = !showConfigPanel_;
  }

  inline void updateSize(int width, int height) {
    if (width <= 0 || height <= 0) {
      return;
    }
    width_ = width;
    height_ = height;
    if (camera_) {
      camera_->setPerspective(glm::radians(CAMERA_FOV),
                              static_cast<float>(width) / static_cast<float>(height),
                              CAMERA_NEAR, CAMERA_FAR);
    }
    if (viewer_) {
      viewer_->resize(width, height);
    }
    if (configPanel_) {
      configPanel_->updateSize(width, height);
    }
  }

  inline void updateGestureZoom(float x, float y) {
    orbitController_->zoomX = x;
    orbitController_->zoomY = y;
  }

  inline void updateGestureRotate(float x, float y) {
    orbitController_->rotateX = x;
    orbitController_->rotateY = y;
  }

  inline void updateGesturePan(float x, float y) {
    orbitController_->panX = x;
    orbitController_->panY = y;
  }

  inline bool wantCaptureKeyboard() {
    return configPanel_->wantCaptureKeyboard();
  }

  inline bool wantCaptureMouse() {
    return configPanel_->wantCaptureMouse();
  }

 private:
  void destroyActiveViewer() {
    if (viewer_) {
      // Ensure main window OpenGL is done reading the previous backend's output texture
      if (glFinish) {
        glFinish();
      }
      viewer_->destroy();
      viewer_.reset();
    }
    rendererType_ = RENDER_TYPE_NONE;
  }

  bool tryCreateViewer(int targetType) {
    std::unique_ptr<Viewer> nextViewer;
    switch (targetType) {
      case Renderer_SOFT:
        nextViewer.reset(new ViewerSoftware(*config_, *camera_));
        break;
      case Renderer_OPENGL:
        nextViewer.reset(new ViewerOpenGL(*config_, *camera_));
        break;
      case Renderer_Vulkan:
        nextViewer.reset(new ViewerVulkan(*config_, *camera_));
        break;
      default:
        LOGE("ViewerManager: unsupported renderer type %d", targetType);
        return false;
    }

    if (!nextViewer->create(width_, height_, outTexId_)) {
      return false;
    }

    viewer_ = std::move(nextViewer);
    rendererType_ = targetType;
    return true;
  }

  void switchBackend(int targetType) {
    destroyActiveViewer();

    if (targetType == Renderer_Vulkan && !RendererVulkan::isAvailable()) {
      LOGW("ViewerManager: Vulkan backend unavailable, fallback to Software");
      targetType = Renderer_SOFT;
      config_->rendererType = Renderer_SOFT;
    }

    if (tryCreateViewer(targetType)) {
      return;
    }

    LOGE("ViewerManager: failed to create viewer for renderer type %d", targetType);
    if (targetType != Renderer_SOFT) {
      config_->rendererType = Renderer_SOFT;
      if (!tryCreateViewer(Renderer_SOFT)) {
        LOGE("ViewerManager: failed to fallback to Software renderer");
      }
    }
  }

 private:
  void *window_ = nullptr;
  int width_ = 0;
  int height_ = 0;
  int outTexId_ = 0;

  std::shared_ptr<Config> config_;
  std::shared_ptr<ConfigPanel> configPanel_;
  std::shared_ptr<Camera> camera_;
  std::shared_ptr<SmoothOrbitController> orbitController_;
  std::shared_ptr<ModelLoader> modelLoader_;

  std::unique_ptr<Viewer> viewer_;

  int rendererType_ = RENDER_TYPE_NONE;
  bool showConfigPanel_ = true;
  bool dumpFrame_ = false;
};

}  // namespace View
}  // namespace SoftGL
