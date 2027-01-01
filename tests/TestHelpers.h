/*
 * SoftGLRender Unit & Functional Tests - Shared Helpers
 */

#pragma once

#include <algorithm>
#include <cctype>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "Base/FileUtils.h"
#include "Base/StringUtils.h"
#include "ImageMetrics.h"
#include "OffscreenViewer.h"
#include "Viewer/Camera.h"
#include "Viewer/Config.h"
#include "Viewer/ModelLoader.h"
#include "json11.hpp"

namespace SoftGL {
namespace Test {

struct TestAssetPaths {
  std::string assetsDir;
  std::string shadersDir;
  std::map<std::string, std::string> models;
  std::map<std::string, std::string> skyboxes;
  bool loaded = false;

  static const TestAssetPaths &instance() {
    static TestAssetPaths inst;
    if (!inst.loaded) {
      inst.init();
    }
    return inst;
  }

 private:
  void init() {
    std::vector<std::string> assetCandidates = {"./assets/"};
#ifdef SOFTGL_ROOT_DIR
    assetCandidates.push_back(std::string(SOFTGL_ROOT_DIR) + "/assets/");
#endif
    for (const auto &dir : assetCandidates) {
      if (FileUtils::exists(dir + "assets.json")) {
        assetsDir = dir;
        break;
      }
    }

    std::vector<std::string> shaderCandidates = {"./shaders/GLSL/"};
#ifdef SOFTGL_ROOT_DIR
    shaderCandidates.push_back(std::string(SOFTGL_ROOT_DIR) + "/src/Viewer/Shader/GLSL/");
#endif
    for (const auto &dir : shaderCandidates) {
      if (FileUtils::exists(dir + "BasicGLSL.vert")) {
        shadersDir = dir;
        break;
      }
    }

    if (!assetsDir.empty()) {
      std::string err;
      auto json = json11::Json::parse(FileUtils::readText(assetsDir + "assets.json"), err);
      if (err.empty()) {
        for (const auto &kv : json["model"].object_items()) {
          models[kv.first] = assetsDir + kv.second["path"].string_value();
        }
        for (const auto &kv : json["skybox"].object_items()) {
          skyboxes[kv.first] = assetsDir + kv.second["path"].string_value();
        }
        loaded = true;
      }
    }
  }
};

// Shared process-lifetime headless OpenGL context (avoids repeated glfwInit/Terminate issues)
class SharedHeadlessGL {
 public:
  static bool ensureInitialized() {
    static SharedHeadlessGL inst;
    return inst.ok_;
  }

 private:
  SharedHeadlessGL() {
    ok_ = ctx_.init(64, 64);
  }
  ~SharedHeadlessGL() {
    ctx_.destroy();
  }

  HeadlessGLContext ctx_;
  bool ok_ = false;
};

inline const char *rendererTypeName(RendererType type) {
  switch (type) {
    case Renderer_SOFT:   return "Software";
    case Renderer_OPENGL: return "OpenGL";
    case Renderer_Vulkan: return "Vulkan";
    default:              return "Unknown";
  }
}

}  // namespace Test
}  // namespace SoftGL
