/*
 * SoftGLRender Functional Test & CLI Offscreen Model Renderer
 *
 * Supports:
 *  - Headless rendering of built-in or custom OBJ/GLTF models to PNG via CLI
 *  - Full control over renderer backend (software/opengl/vulkan), resolution,
 *    camera, lighting, skybox/IBL, shadows, AA (none/msaa/fxaa), wireframe,
 *    reverse-Z, mipmaps, face culling, depth test, clear/ambient colors, etc.
 *  - Optional depth buffer and shadow map dumps
 *  - Image statistics, sanity verification (--verify), and golden image diff (--compare)
 *  - Built-in functional regression test suite (--run-suite)
 */

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "Base/FileUtils.h"
#include "Base/GLMInc.h"
#include "Base/ImageUtils.h"
#include "Base/Logger.h"
#include "Base/Platform.h"
#include "Base/StringUtils.h"
#include "Viewer/Camera.h"
#include "Viewer/Config.h"
#include "Viewer/ModelLoader.h"
#include "Viewer/OrbitController.h"
#include "json11.hpp"

#include "ImageMetrics.h"
#include "OffscreenViewer.h"

#ifdef PLATFORM_WINDOWS
#include <direct.h>
#define MKDIR_SINGLE(p) _mkdir(p)
#else
#include <sys/stat.h>
#include <sys/types.h>
#define MKDIR_SINGLE(p) mkdir(p, 0755)
#endif

namespace {

using namespace SoftGL;
using namespace SoftGL::View;
using namespace SoftGL::Test;

std::string toLower(const std::string &s) {
  std::string out = s;
  std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) {
    return static_cast<char>(std::tolower(c));
  });
  return out;
}

std::string ensureTrailingSlash(const std::string &dir) {
  if (dir.empty()) {
    return dir;
  }
  char last = dir[dir.size() - 1];
  if (last == '/' || last == '\\') {
    return dir;
  }
  return dir + "/";
}

bool createDirectoriesRecursive(const std::string &dirPath) {
  if (dirPath.empty()) {
    return true;
  }
  std::string path = dirPath;
  for (size_t i = 0; i < path.size(); i++) {
    if (path[i] == '\\') {
      path[i] = '/';
    }
  }
  std::string current;
  size_t pos = 0;
  if (!path.empty() && path[0] == '/') {
    current = "/";
    pos = 1;
  }
  while (pos < path.size()) {
    size_t slash = path.find('/', pos);
    std::string part = (slash == std::string::npos) ? path.substr(pos) : path.substr(pos, slash - pos);
    if (!part.empty()) {
      if (!current.empty() && current[current.size() - 1] != '/') {
        current += "/";
      }
      current += part;
      MKDIR_SINGLE(current.c_str());
    }
    if (slash == std::string::npos) {
      break;
    }
    pos = slash + 1;
  }
  return true;
}

void ensureParentDirExists(const std::string &filePath) {
  size_t slash = filePath.find_last_of("/\\");
  if (slash != std::string::npos && slash > 0) {
    createDirectoriesRecursive(filePath.substr(0, slash));
  }
}

bool parseBoolFlag(const std::string &val, bool &out) {
  std::string l = toLower(val);
  if (l == "1" || l == "true" || l == "yes" || l == "on") {
    out = true;
    return true;
  }
  if (l == "0" || l == "false" || l == "no" || l == "off") {
    out = false;
    return true;
  }
  return false;
}

bool parseFloatList(const std::string &val, std::vector<float> &out, size_t expectedCount) {
  out.clear();
  std::stringstream ss(val);
  std::string item;
  while (std::getline(ss, item, ',')) {
    if (item.empty()) {
      return false;
    }
    char *endPtr = nullptr;
    float f = std::strtof(item.c_str(), &endPtr);
    if (endPtr == item.c_str() || *endPtr != '\0') {
      return false;
    }
    out.push_back(f);
  }
  return out.size() == expectedCount;
}

bool parseVec2(const std::string &val, glm::vec2 &out) {
  std::vector<float> v;
  if (!parseFloatList(val, v, 2)) return false;
  out = glm::vec2(v[0], v[1]);
  return true;
}

bool parseVec3(const std::string &val, glm::vec3 &out) {
  std::vector<float> v;
  if (!parseFloatList(val, v, 3)) return false;
  out = glm::vec3(v[0], v[1], v[2]);
  return true;
}

bool parseVec4(const std::string &val, glm::vec4 &out) {
  std::vector<float> v;
  if (!parseFloatList(val, v, 4)) return false;
  out = glm::vec4(v[0], v[1], v[2], v[3]);
  return true;
}

bool parseInt(const std::string &val, int &out) {
  if (val.empty()) return false;
  char *endPtr = nullptr;
  long v = std::strtol(val.c_str(), &endPtr, 10);
  if (endPtr == val.c_str() || *endPtr != '\0') return false;
  out = static_cast<int>(v);
  return true;
}

bool parseFloat(const std::string &val, float &out) {
  if (val.empty()) return false;
  char *endPtr = nullptr;
  float v = std::strtof(val.c_str(), &endPtr);
  if (endPtr == val.c_str() || *endPtr != '\0') return false;
  out = v;
  return true;
}

const char *rendererNameStr(int type) {
  switch (type) {
    case Renderer_SOFT: return "software";
    case Renderer_OPENGL: return "opengl";
    case Renderer_Vulkan: return "vulkan";
    default: return "unknown";
  }
}

const char *aaNameStr(int aaType) {
  switch (aaType) {
    case AAType_NONE: return "none";
    case AAType_MSAA: return "msaa";
    case AAType_FXAA: return "fxaa";
    default: return "unknown";
  }
}

struct AssetRegistry {
  std::string assetsDir;
  std::string shadersDir;
  std::map<std::string, std::string> models;
  std::map<std::string, std::string> skyboxes;

  bool load(const std::string &explicitAssetsDir, const std::string &explicitShadersDir) {
    // Resolve assets directory
    std::vector<std::string> assetCandidates;
    if (!explicitAssetsDir.empty()) {
      assetCandidates.push_back(ensureTrailingSlash(explicitAssetsDir));
    } else {
      assetCandidates.push_back("./assets/");
#ifdef SOFTGL_ROOT_DIR
      assetCandidates.push_back(std::string(SOFTGL_ROOT_DIR) + "/assets/");
#endif
    }

    for (const auto &dir : assetCandidates) {
      if (FileUtils::exists(dir + "assets.json")) {
        assetsDir = dir;
        break;
      }
    }

    // Resolve shaders directory
    std::vector<std::string> shaderCandidates;
    if (!explicitShadersDir.empty()) {
      shaderCandidates.push_back(ensureTrailingSlash(explicitShadersDir));
    } else {
      shaderCandidates.push_back("./shaders/GLSL/");
#ifdef SOFTGL_ROOT_DIR
      shaderCandidates.push_back(std::string(SOFTGL_ROOT_DIR) + "/src/Viewer/Shader/GLSL/");
#endif
    }

    for (const auto &dir : shaderCandidates) {
      if (FileUtils::exists(dir + "BasicGLSL.vert")) {
        shadersDir = dir;
        break;
      }
    }

    if (assetsDir.empty()) {
      std::cerr << "[ERROR] Cannot locate assets/assets.json. Use --assets-dir <path>." << std::endl;
      return false;
    }

    std::string configStr = FileUtils::readText(assetsDir + "assets.json");
    if (configStr.empty()) {
      std::cerr << "[ERROR] Failed to read " << assetsDir << "assets.json" << std::endl;
      return false;
    }

    std::string err;
    const auto json = json11::Json::parse(configStr, err);
    if (!err.empty()) {
      std::cerr << "[ERROR] Failed to parse assets.json: " << err << std::endl;
      return false;
    }

    for (const auto &kv : json["model"].object_items()) {
      models[kv.first] = assetsDir + kv.second["path"].string_value();
    }
    for (const auto &kv : json["skybox"].object_items()) {
      skyboxes[kv.first] = assetsDir + kv.second["path"].string_value();
    }
    return true;
  }

  std::string resolveModelPath(const std::string &nameOrPath, std::string &resolvedName) const {
    auto it = models.find(nameOrPath);
    if (it != models.end()) {
      resolvedName = it->first;
      return it->second;
    }
    std::string lowerTarget = toLower(nameOrPath);
    for (const auto &kv : models) {
      if (toLower(kv.first) == lowerTarget) {
        resolvedName = kv.first;
        return kv.second;
      }
    }
    // Treat as direct path
    if (FileUtils::exists(nameOrPath)) {
      resolvedName = nameOrPath;
      return nameOrPath;
    }
    if (!assetsDir.empty() && FileUtils::exists(assetsDir + nameOrPath)) {
      resolvedName = nameOrPath;
      return assetsDir + nameOrPath;
    }
    return "";
  }

  std::string resolveSkyboxPath(const std::string &nameOrPath, std::string &resolvedName) const {
    auto it = skyboxes.find(nameOrPath);
    if (it != skyboxes.end()) {
      resolvedName = it->first;
      return it->second;
    }
    std::string lowerTarget = toLower(nameOrPath);
    for (const auto &kv : skyboxes) {
      if (toLower(kv.first) == lowerTarget) {
        resolvedName = kv.first;
        return kv.second;
      }
    }
    // Direct path (either file or directory ending with '/')
    if (StringUtils::endsWith(nameOrPath, "/")) {
      if (FileUtils::exists(nameOrPath + "right.jpg")) {
        resolvedName = nameOrPath;
        return nameOrPath;
      }
      if (!assetsDir.empty() && FileUtils::exists(assetsDir + nameOrPath + "right.jpg")) {
        resolvedName = nameOrPath;
        return assetsDir + nameOrPath;
      }
    } else {
      if (FileUtils::exists(nameOrPath)) {
        resolvedName = nameOrPath;
        return nameOrPath;
      }
      if (!assetsDir.empty() && FileUtils::exists(assetsDir + nameOrPath)) {
        resolvedName = nameOrPath;
        return assetsDir + nameOrPath;
      }
    }
    return "";
  }
};

struct RenderParams {
  std::string assetsDir;
  std::string shadersDir;

  std::string model = "DamagedHelmet";
  std::string skybox = "none";

  std::string outputPath = "render_output.png";
  std::string dumpDepthPath;
  std::string dumpShadowPath;
  bool noSave = false;

  int width = 800;
  int height = 600;
  int frames = 1;

  int rendererType = Renderer_SOFT;
  int aaType = AAType_NONE;

  bool wireframe = false;
  bool worldAxis = true;
  bool showFloor = true;
  bool shadowExplicit = false;
  bool shadowMap = true;
  bool showSkybox = false;
  bool pbrIbl = false;
  bool mipmaps = false;
  bool cullFace = true;
  bool depthTest = true;
  bool reverseZ = false;

  glm::vec4 clearColor = glm::vec4(0.f, 0.f, 0.f, 1.f);
  glm::vec3 ambientColor = glm::vec3(0.5f, 0.5f, 0.5f);

  bool showLight = true;
  glm::vec3 pointLightColor = glm::vec3(0.5f, 0.5f, 0.5f);
  float lightAngleDeg = 235.f;
  bool lightPosExplicit = false;
  glm::vec3 pointLightPosition = glm::vec3(0.f);

  // Camera
  bool cameraPoseExplicit = false;
  glm::vec3 eye = glm::vec3(-1.5f, 3.0f, 3.0f);
  glm::vec3 center = glm::vec3(0.0f, 1.0f, 0.0f);
  glm::vec3 up = glm::vec3(0.0f, 1.0f, 0.0f);
  float fovDeg = CAMERA_FOV;
  float nearPlane = CAMERA_NEAR;
  float farPlane = CAMERA_FAR;

  bool hasOrbitRotate = false;
  glm::vec2 orbitRotate = glm::vec2(0.f);
  bool hasOrbitPan = false;
  glm::vec2 orbitPan = glm::vec2(0.f);
  bool hasOrbitZoom = false;
  float orbitZoom = 0.f;

  // Verification / Diff / Suite
  bool listModels = false;
  bool listSkyboxes = false;
  bool verify = false;
  double minCoverage = 0.01;
  std::string comparePath;
  std::string diffOutputPath;
  double maxRmse = -1.0;

  bool runSuite = false;
  std::string outputDir = "./test_outputs";

  LogLevel logLevel = LOG_WARNING;
};

struct RenderResult {
  bool success = false;
  std::string errorMsg;
  std::shared_ptr<Buffer<RGBA>> colorBuffer;  // OpenGL bottom-up layout
  ImageStats stats{};
  size_t triangleCount = 0;
  double loadMs = 0.0;
  double renderMs = 0.0;
};

void printUsage(const char *progName) {
  std::cout
      << "SoftGLRender Functional Test & CLI Renderer\n\n"
      << "Usage:\n"
      << "  " << progName << " [options]\n\n"
      << "General & Discovery:\n"
      << "  -h, --help                   Show this help message\n"
      << "  --list-models                List available models from assets.json\n"
      << "  --list-skyboxes              List available skyboxes from assets.json\n"
      << "  --assets-dir <dir>           Path to assets directory (auto-detected by default)\n"
      << "  --shaders-dir <dir>          Path to GLSL shaders directory (auto-detected by default)\n"
      << "  --log-level <level>          info | debug | warn | error (default: warn)\n\n"
      << "Model & Output:\n"
      << "  -m, --model <name|path>      Model name from assets.json or file path (default: DamagedHelmet)\n"
      << "  -o, --output <path.png>      Output PNG file path (default: render_output.png)\n"
      << "  -W, --width <px>             Output width in pixels (default: 800)\n"
      << "  -H, --height <px>            Output height in pixels (default: 600)\n"
      << "  --dump-depth <path.png>      Also dump depth buffer visualization PNG\n"
      << "  --dump-shadow <path.png>     Also dump shadow map visualization PNG\n"
      << "  --no-save                    Render without writing color PNG to disk\n"
      << "  --frames <n>                 Number of frames to render (default: 1)\n\n"
      << "Renderer & Pipeline Options:\n"
      << "  -r, --renderer <backend>     software | opengl | vulkan (default: software)\n"
      << "  --aa <mode>                  none | msaa | fxaa (default: none)\n"
      << "  --wireframe <0|1>            Enable wireframe mode (default: 0)\n"
      << "  --world-axis <0|1>           Draw world grid/axis (default: 1)\n"
      << "  --floor <0|1>                Draw shadow floor (default: 1)\n"
      << "  --shadow <0|1>               Enable shadow mapping (default: follows --floor)\n"
      << "  --skybox <none|name|path>    Skybox name from assets.json or path (default: none)\n"
      << "  --ibl <0|1>                  Enable PBR IBL lighting (default: 0; auto-enables Lake skybox if none)\n"
      << "  --mipmaps <0|1>              Enable texture mipmaps (default: 0)\n"
      << "  --cull-face <0|1>            Enable back-face culling (default: 1)\n"
      << "  --depth-test <0|1>           Enable depth testing (default: 1)\n"
      << "  --reverse-z <0|1>            Enable Reverse-Z depth buffer (default: 0)\n\n"
      << "Colors & Lighting:\n"
      << "  --clear-color <r,g,b,a>      Clear color in [0,1] (default: 0,0,0,1)\n"
      << "  --ambient <r,g,b>            Ambient light color in [0,1] (default: 0.5,0.5,0.5)\n"
      << "  --light <0|1>                Enable point light (default: 1)\n"
      << "  --light-color <r,g,b>        Point light color in [0,1] (default: 0.5,0.5,0.5)\n"
      << "  --light-angle <deg>          Point light orbit angle in degrees (default: 235)\n"
      << "  --light-pos <x,y,z>          Explicit point light position (overrides --light-angle)\n\n"
      << "Camera:\n"
      << "  --eye <x,y,z>                Camera eye position (default: -1.5,3,3)\n"
      << "  --center <x,y,z>             Camera look-at target (default: 0,1,0)\n"
      << "  --up <x,y,z>                 Camera up vector (default: 0,1,0)\n"
      << "  --fov <deg>                  Vertical FOV in degrees (default: 60)\n"
      << "  --near <val>                 Near clip plane (default: 0.01)\n"
      << "  --far <val>                  Far clip plane (default: 100)\n"
      << "  --orbit-rotate <dx,dy>       Apply OrbitController rotation delta in pixels\n"
      << "  --orbit-pan <dx,dy>          Apply OrbitController pan delta in pixels\n"
      << "  --orbit-zoom <dy>            Apply OrbitController zoom delta\n\n"
      << "Testing & Comparison:\n"
      << "  --verify                     Verify rendered output is valid and non-empty\n"
      << "  --min-coverage <ratio>       Min non-background pixel ratio for --verify (default: 0.01)\n"
      << "  --compare <ref.png>          Compare rendered image against reference PNG\n"
      << "  --max-rmse <val>             Fail if RMSE vs --compare exceeds threshold\n"
      << "  --diff-output <path.png>     Write 4x amplified visual diff PNG (requires --compare)\n"
      << "  --run-suite                  Run built-in functional test suite\n"
      << "  --output-dir <dir>           Output directory for --run-suite (default: ./test_outputs)\n\n"
      << "Examples:\n"
      << "  " << progName << " --model DamagedHelmet --width 800 --height 600 -o helmet.png\n"
      << "  " << progName << " --model BoomBox --skybox Lake --ibl 1 --aa msaa -o boombox_ibl.png\n"
      << "  " << progName << " --model AfricanHead --wireframe 1 --floor 0 --eye 0,1.5,3.5 -o head_wire.png\n"
      << "  " << progName << " --model DamagedHelmet --renderer software --compare ref.png --max-rmse 2.0\n"
      << "  " << progName << " --run-suite --renderer software --width 256 --height 256 --output-dir out/\n";
}

Config buildConfigFromParams(const RenderParams &p, const AssetRegistry &registry, std::string &errOut) {
  Config cfg;
  cfg.rendererType = p.rendererType;
  cfg.aaType = p.aaType;

  cfg.wireframe = p.wireframe;
  cfg.worldAxis = p.worldAxis;
  cfg.showFloor = p.showFloor;
  cfg.shadowMap = p.shadowExplicit ? p.shadowMap : p.showFloor;
  cfg.showSkybox = p.showSkybox;
  cfg.pbrIbl = p.pbrIbl;
  cfg.mipmaps = p.mipmaps;
  cfg.cullFace = p.cullFace;
  cfg.depthTest = p.depthTest;
  cfg.reverseZ = p.reverseZ;

  cfg.clearColor = p.clearColor;
  cfg.ambientColor = p.ambientColor;
  cfg.showLight = p.showLight;
  cfg.pointLightColor = p.pointLightColor;

  if (p.lightPosExplicit) {
    cfg.pointLightPosition = p.pointLightPosition;
  } else {
    float rad = glm::radians(p.lightAngleDeg);
    cfg.pointLightPosition = 2.f * glm::vec3(std::sin(rad), 1.2f, std::cos(rad));
  }

  // Resolve model
  std::string modelName;
  std::string modelPath = registry.resolveModelPath(p.model, modelName);
  if (modelPath.empty()) {
    errOut = "Model not found: " + p.model;
    return cfg;
  }
  cfg.modelName = modelName;
  cfg.modelPath = modelPath;

  // Resolve skybox
  std::string skyboxKey = p.skybox;
  if (cfg.pbrIbl && (skyboxKey.empty() || toLower(skyboxKey) == "none")) {
    skyboxKey = "Lake";
  }
  if (!skyboxKey.empty() && toLower(skyboxKey) != "none") {
    std::string skyboxName;
    std::string skyboxPath = registry.resolveSkyboxPath(skyboxKey, skyboxName);
    if (skyboxPath.empty()) {
      errOut = "Skybox not found: " + skyboxKey;
      return cfg;
    }
    cfg.skyboxName = skyboxName;
    cfg.skyboxPath = skyboxPath;
    cfg.showSkybox = true;
  } else {
    cfg.showSkybox = false;
    cfg.pbrIbl = false;
  }

  return cfg;
}

void setupCameraFromParams(const RenderParams &p, Camera &camera) {
  camera.setPerspective(glm::radians(p.fovDeg),
                        static_cast<float>(p.width) / static_cast<float>(p.height),
                        p.nearPlane,
                        p.farPlane);
  camera.setReverseZ(p.reverseZ);

  if (!p.cameraPoseExplicit && (p.hasOrbitRotate || p.hasOrbitPan || p.hasOrbitZoom)) {
    OrbitController orbit(camera);
    orbit.update();
    if (p.hasOrbitRotate) {
      orbit.rotateByPixels(p.orbitRotate.x, p.orbitRotate.y);
    }
    if (p.hasOrbitPan) {
      orbit.panByPixels(p.orbitPan.x, p.orbitPan.y);
    }
    if (p.hasOrbitZoom) {
      orbit.zoomByPixels(0.0, p.orbitZoom);
    }
    orbit.update();
  } else {
    camera.lookAt(p.eye, p.center, p.up);
  }
  camera.update();
}

RenderResult executeRender(const RenderParams &p,
                           const AssetRegistry &registry,
                           HeadlessGLContext *sharedGLCtx = nullptr) {
  RenderResult res;
  if (p.width <= 0 || p.height <= 0) {
    res.errorMsg = "Invalid resolution: width and height must be positive";
    return res;
  }
  if (p.frames <= 0) {
    res.errorMsg = "Invalid --frames count: must be >= 1";
    return res;
  }

  std::string cfgErr;
  Config config = buildConfigFromParams(p, registry, cfgErr);
  if (!cfgErr.empty()) {
    res.errorMsg = cfgErr;
    return res;
  }

  if ((config.rendererType == Renderer_OPENGL || config.rendererType == Renderer_Vulkan) &&
      registry.shadersDir.empty()) {
    res.errorMsg = "Cannot locate GLSL shaders directory. Use --shaders-dir <path>.";
    return res;
  }

  // Ensure OpenGL context if needed
  std::unique_ptr<HeadlessGLContext> localGLCtx;
  if (config.rendererType == Renderer_OPENGL && sharedGLCtx == nullptr) {
    localGLCtx.reset(new HeadlessGLContext());
    if (!localGLCtx->init(p.width, p.height)) {
      res.errorMsg = "Failed to initialize headless OpenGL context (GLFW/GLAD)";
      return res;
    }
  }

  // Camera
  Camera camera;
  setupCameraFromParams(p, camera);

  // Load model & skybox
  auto tLoadStart = std::chrono::steady_clock::now();
  ModelLoader loader(config);
  if (!loader.loadModel(config.modelPath)) {
    res.errorMsg = "Failed to load model: " + config.modelPath;
    return res;
  }
  if (config.showSkybox && !config.skyboxPath.empty()) {
    if (!loader.loadSkybox(config.skyboxPath)) {
      res.errorMsg = "Failed to load skybox: " + config.skyboxPath;
      return res;
    }
  }

  // Sync point light vertex and color with config
  DemoScene &scene = loader.getScene();
  scene.pointLight.vertexes[0].a_position = config.pointLightPosition;
  scene.pointLight.UpdateVertexes();
  scene.pointLight.material->baseColor = glm::vec4(config.pointLightColor, 1.f);
  config.triangleCount_ = loader.getModelPrimitiveCnt();
  res.triangleCount = config.triangleCount_;

  auto tLoadEnd = std::chrono::steady_clock::now();
  res.loadMs = std::chrono::duration<double, std::milli>(tLoadEnd - tLoadStart).count();

  // Create offscreen viewer
  std::unique_ptr<IOffscreenViewer> viewer;
  switch (config.rendererType) {
    case Renderer_SOFT:
      viewer.reset(new OffscreenViewerSoftware(config, camera));
      break;
    case Renderer_OPENGL:
      viewer.reset(new OffscreenViewerOpenGL(config, camera, registry.shadersDir));
      break;
    case Renderer_Vulkan:
      viewer.reset(new OffscreenViewerVulkan(config, camera, registry.shadersDir));
      break;
    default:
      res.errorMsg = "Unsupported renderer type";
      return res;
  }

  if (!viewer->create(p.width, p.height)) {
    res.errorMsg = std::string("Failed to create viewer for renderer: ") + rendererNameStr(config.rendererType);
    return res;
  }

  // Render frames
  auto tRenderStart = std::chrono::steady_clock::now();
  for (int i = 0; i < p.frames; i++) {
    viewer->configRenderer();
    viewer->drawFrame(scene);
  }
  viewer->waitRenderIdle();
  auto tRenderEnd = std::chrono::steady_clock::now();
  res.renderMs = std::chrono::duration<double, std::milli>(tRenderEnd - tRenderStart).count();

  // Readback color buffer
  res.colorBuffer = viewer->readColorBuffer();
  if (!res.colorBuffer) {
    viewer->destroy();
    res.errorMsg = "Failed to read back rendered color buffer";
    return res;
  }

  // Optional depth & shadow dumps
  if (!p.dumpDepthPath.empty()) {
    ensureParentDirExists(p.dumpDepthPath);
    if (!viewer->dumpDepthBuffer(p.dumpDepthPath)) {
      std::cerr << "[WARN] Failed to dump depth buffer to " << p.dumpDepthPath << std::endl;
    }
  }
  if (!p.dumpShadowPath.empty() && config.shadowMap) {
    ensureParentDirExists(p.dumpShadowPath);
    if (!viewer->dumpShadowMap(p.dumpShadowPath)) {
      std::cerr << "[WARN] Failed to dump shadow map to " << p.dumpShadowPath << std::endl;
    }
  }

  // Clean up scene GPU resources before destroying viewer/renderer
  viewer->waitRenderIdle();
  loader.resetAllModelStates();
  scene.resetStates();
  viewer->destroy();

  // Compute statistics
  RGBA bgColor = clearColorToRGBA(config.clearColor);
  res.stats = computeImageStats(*res.colorBuffer, bgColor);

  // Save color PNG
  if (!p.noSave && !p.outputPath.empty()) {
    ensureParentDirExists(p.outputPath);
    ImageUtils::writeImage(p.outputPath.c_str(),
                           static_cast<int>(res.colorBuffer->getWidth()),
                           static_cast<int>(res.colorBuffer->getHeight()),
                           4,
                           res.colorBuffer->getRawDataPtr(),
                           static_cast<int>(res.colorBuffer->getWidth()) * 4,
                           true);
  }

  res.success = true;
  return res;
}

void printStatsLine(const std::string &label, const RenderResult &res) {
  std::cout << "[" << label << "] "
            << res.stats.width << "x" << res.stats.height
            << " | tris=" << res.triangleCount
            << " | load=" << std::fixed << std::setprecision(1) << res.loadMs << "ms"
            << " | render=" << std::fixed << std::setprecision(1) << res.renderMs << "ms"
            << " | coverage=" << std::fixed << std::setprecision(2) << (res.stats.nonBgRatio * 100.0) << "%"
            << " | meanRGB=(" << std::setprecision(1) << res.stats.meanR << "," << res.stats.meanG << "," << res.stats.meanB << ")"
            << " | lumaStd=" << std::setprecision(2) << res.stats.lumaStdDev
            << " | hash=0x" << std::hex << res.stats.fnv1aHash << std::dec
            << std::endl;
}

int runFunctionalSuite(const RenderParams &baseParams, const AssetRegistry &registry) {
  createDirectoriesRecursive(baseParams.outputDir);
  std::string outDir = ensureTrailingSlash(baseParams.outputDir);

  std::unique_ptr<HeadlessGLContext> sharedGL;
  if (baseParams.rendererType == Renderer_OPENGL) {
    sharedGL.reset(new HeadlessGLContext());
    if (!sharedGL->init(baseParams.width, baseParams.height)) {
      std::cerr << "[FAIL] Could not initialize headless OpenGL context for test suite." << std::endl;
      return 1;
    }
  }

  std::cout << "=== SoftGLRender Functional Test Suite ===" << std::endl;
  std::cout << "Renderer: " << rendererNameStr(baseParams.rendererType)
            << " | Size: " << baseParams.width << "x" << baseParams.height
            << " | OutputDir: " << outDir << std::endl;

  int passed = 0;
  int failed = 0;

  auto makeBase = [&](const std::string &caseName, const std::string &modelName) -> RenderParams {
    RenderParams p = baseParams;
    p.model = modelName;
    p.outputPath = outDir + caseName + ".png";
    p.noSave = false;
    p.frames = 1;
    p.wireframe = false;
    p.worldAxis = true;
    p.showFloor = true;
    p.shadowExplicit = false;
    p.shadowMap = true;
    p.skybox = "none";
    p.showSkybox = false;
    p.pbrIbl = false;
    p.mipmaps = false;
    p.cullFace = true;
    p.depthTest = true;
    p.reverseZ = false;
    p.aaType = AAType_NONE;
    p.clearColor = glm::vec4(0.f, 0.f, 0.f, 1.f);
    p.cameraPoseExplicit = false;
    p.hasOrbitRotate = false;
    p.hasOrbitPan = false;
    p.hasOrbitZoom = false;
    p.dumpDepthPath.clear();
    p.dumpShadowPath.clear();
    return p;
  };

  auto checkCase = [&](const std::string &name, bool ok, const std::string &detail) {
    if (ok) {
      passed++;
      std::cout << "  [PASS] " << name << (detail.empty() ? "" : (" - " + detail)) << std::endl;
    } else {
      failed++;
      std::cerr << "  [FAIL] " << name << (detail.empty() ? "" : (" - " + detail)) << std::endl;
    }
  };

  // 1. Blinn-Phong OBJ model (AfricanHead)
  RenderResult resHead;
  {
    RenderParams p = makeBase("01_african_head_blinnphong", "AfricanHead");
    p.dumpShadowPath = outDir + "01_african_head_shadow.png";
    p.dumpDepthPath = outDir + "01_african_head_depth.png";
    resHead = executeRender(p, registry, sharedGL.get());
    bool ok = resHead.success && resHead.stats.nonBgRatio > 0.05 && resHead.stats.lumaStdDev > 5.0;
    if (resHead.success) printStatsLine("01_african_head", resHead);
    checkCase("01_african_head_blinnphong", ok, resHead.success ? "" : resHead.errorMsg);
  }

  // 2. PBR GLTF model baseline (DamagedHelmet)
  RenderResult resHelmet;
  {
    RenderParams p = makeBase("02_damaged_helmet_pbr", "DamagedHelmet");
    resHelmet = executeRender(p, registry, sharedGL.get());
    bool ok = resHelmet.success && resHelmet.stats.nonBgRatio > 0.05 && resHelmet.stats.lumaStdDev > 5.0;
    if (resHelmet.success) printStatsLine("02_damaged_helmet", resHelmet);
    checkCase("02_damaged_helmet_pbr", ok, resHelmet.success ? "" : resHelmet.errorMsg);
  }

  // 3. Alpha-blended PBR GLTF model (GlassTable)
  {
    RenderParams p = makeBase("03_glasstable_blend", "GlassTable");
    RenderResult res = executeRender(p, registry, sharedGL.get());
    bool ok = res.success && res.stats.nonBgRatio > 0.05 && res.stats.lumaStdDev > 5.0;
    if (res.success) printStatsLine("03_glasstable", res);
    checkCase("03_glasstable_blend", ok, res.success ? "" : res.errorMsg);
  }

  // 4. Wireframe vs Solid (Cube)
  {
    RenderParams pSolid = makeBase("04a_cube_solid", "Cube");
    pSolid.showFloor = false;
    pSolid.worldAxis = false;
    pSolid.shadowExplicit = true;
    pSolid.shadowMap = false;
    RenderResult rSolid = executeRender(pSolid, registry, sharedGL.get());

    RenderParams pWire = pSolid;
    pWire.wireframe = true;
    pWire.outputPath = outDir + "04b_cube_wireframe.png";
    RenderResult rWire = executeRender(pWire, registry, sharedGL.get());

    bool ok = rSolid.success && rWire.success &&
              rSolid.stats.nonBgRatio > 0.05 &&
              rWire.stats.nonBgRatio > 0.005 &&
              rWire.stats.nonBgRatio < rSolid.stats.nonBgRatio;
    if (rWire.success) printStatsLine("04b_cube_wireframe", rWire);
    checkCase("04_cube_wireframe", ok, ok ? "wireframe coverage < solid coverage" : "wireframe check failed");
  }

  // 5. MSAA 4x vs baseline (DamagedHelmet)
  {
    RenderParams p = makeBase("05_damaged_helmet_msaa", "DamagedHelmet");
    p.aaType = AAType_MSAA;
    RenderResult res = executeRender(p, registry, sharedGL.get());
    bool ok = res.success && res.stats.nonBgRatio > 0.05;
    std::string detail;
    if (ok && resHelmet.success) {
      ImageDiffMetrics diff = compareImages(*res.colorBuffer, *resHelmet.colorBuffer);
      std::ostringstream oss;
      oss << "vs non-AA RMSE=" << std::fixed << std::setprecision(2) << diff.rmse
          << ", diffPixels=" << std::setprecision(2) << (diff.diffPixelRatio * 100.0) << "%";
      detail = oss.str();
      ok = diff.sizeMatched && diff.rmse < 20.0;
    }
    if (res.success) printStatsLine("05_msaa", res);
    checkCase("05_damaged_helmet_msaa", ok, res.success ? detail : res.errorMsg);
  }

  // 6. FXAA vs baseline (DamagedHelmet)
  {
    RenderParams p = makeBase("06_damaged_helmet_fxaa", "DamagedHelmet");
    p.aaType = AAType_FXAA;
    RenderResult res = executeRender(p, registry, sharedGL.get());
    bool ok = res.success && res.stats.nonBgRatio > 0.05;
    std::string detail;
    if (ok && resHelmet.success) {
      ImageDiffMetrics diff = compareImages(*res.colorBuffer, *resHelmet.colorBuffer);
      std::ostringstream oss;
      oss << "vs non-AA RMSE=" << std::fixed << std::setprecision(2) << diff.rmse;
      detail = oss.str();
      ok = diff.sizeMatched && diff.rmse < 25.0;
    }
    if (res.success) printStatsLine("06_fxaa", res);
    checkCase("06_damaged_helmet_fxaa", ok, res.success ? detail : res.errorMsg);
  }

  // 7. Reverse-Z consistency vs normal-Z (DamagedHelmet)
  {
    RenderParams p = makeBase("07_damaged_helmet_reversez", "DamagedHelmet");
    p.reverseZ = true;
    RenderResult res = executeRender(p, registry, sharedGL.get());
    bool ok = res.success && res.stats.nonBgRatio > 0.05;
    std::string detail;
    if (ok && resHelmet.success) {
      ImageDiffMetrics diff = compareImages(*res.colorBuffer, *resHelmet.colorBuffer);
      std::ostringstream oss;
      oss << "vs normal-Z RMSE=" << std::fixed << std::setprecision(2) << diff.rmse;
      detail = oss.str();
      ok = diff.sizeMatched && diff.rmse < 8.0;
    }
    if (res.success) printStatsLine("07_reversez", res);
    checkCase("07_damaged_helmet_reversez", ok, res.success ? detail : res.errorMsg);
  }

  // 8. Shadow toggle effect (Brickwall)
  {
    RenderParams pOn = makeBase("08a_brickwall_shadow_on", "Brickwall");
    pOn.shadowExplicit = true;
    pOn.shadowMap = true;
    RenderResult rOn = executeRender(pOn, registry, sharedGL.get());

    RenderParams pOff = pOn;
    pOff.shadowMap = false;
    pOff.outputPath = outDir + "08b_brickwall_shadow_off.png";
    RenderResult rOff = executeRender(pOff, registry, sharedGL.get());

    bool ok = rOn.success && rOff.success;
    std::string detail;
    if (ok) {
      ImageDiffMetrics diff = compareImages(*rOn.colorBuffer, *rOff.colorBuffer);
      std::ostringstream oss;
      oss << "shadow on vs off RMSE=" << std::fixed << std::setprecision(2) << diff.rmse
          << ", diffPixels=" << std::setprecision(2) << (diff.diffPixelRatio * 100.0) << "%";
      detail = oss.str();
      ok = diff.sizeMatched && diff.diffPixels > 0;
    }
    if (rOn.success) printStatsLine("08a_shadow_on", rOn);
    checkCase("08_brickwall_shadow_toggle", ok, detail);
  }

  // 9. Mipmaps enabled (Brickwall)
  {
    RenderParams p = makeBase("09_brickwall_mipmaps", "Brickwall");
    p.mipmaps = true;
    RenderResult res = executeRender(p, registry, sharedGL.get());
    bool ok = res.success && res.stats.nonBgRatio > 0.05 && res.stats.lumaStdDev > 5.0;
    if (res.success) printStatsLine("09_mipmaps", res);
    checkCase("09_brickwall_mipmaps", ok, res.success ? "" : res.errorMsg);
  }

  // 10. Skybox + PBR IBL (DamagedHelmet + Lake)
  {
    RenderParams p = makeBase("10_damaged_helmet_skybox_ibl", "DamagedHelmet");
    p.skybox = "Lake";
    p.showSkybox = true;
    p.pbrIbl = true;
    RenderResult res = executeRender(p, registry, sharedGL.get());
    // Skybox covers the entire background so non-clear coverage should be very high.
    bool ok = res.success && res.stats.nonBgRatio > 0.90 && res.stats.lumaStdDev > 5.0;
    std::string detail;
    if (ok && resHelmet.success) {
      ImageDiffMetrics diff = compareImages(*res.colorBuffer, *resHelmet.colorBuffer);
      std::ostringstream oss;
      oss << "vs no-IBL RMSE=" << std::fixed << std::setprecision(2) << diff.rmse;
      detail = oss.str();
      ok = diff.diffPixels > 0;
    }
    if (res.success) printStatsLine("10_skybox_ibl", res);
    checkCase("10_damaged_helmet_skybox_ibl", ok, res.success ? detail : res.errorMsg);
  }

  // 11. Custom Camera View & Lighting (BoomBox)
  {
    RenderParams pDefault = makeBase("11a_boombox_default", "BoomBox");
    RenderResult rDef = executeRender(pDefault, registry, sharedGL.get());

    RenderParams pCustom = makeBase("11b_boombox_custom_cam", "BoomBox");
    pCustom.cameraPoseExplicit = true;
    pCustom.eye = glm::vec3(2.2f, 2.0f, 2.5f);
    pCustom.center = glm::vec3(0.0f, 1.0f, 0.0f);
    pCustom.fovDeg = 45.f;
    pCustom.lightAngleDeg = 60.f;
    pCustom.pointLightColor = glm::vec3(0.9f, 0.8f, 0.7f);
    RenderResult rCust = executeRender(pCustom, registry, sharedGL.get());

    bool ok = rDef.success && rCust.success && rCust.stats.nonBgRatio > 0.05;
    std::string detail;
    if (ok) {
      ImageDiffMetrics diff = compareImages(*rDef.colorBuffer, *rCust.colorBuffer);
      std::ostringstream oss;
      oss << "default vs custom cam RMSE=" << std::fixed << std::setprecision(2) << diff.rmse;
      detail = oss.str();
      ok = diff.diffPixels > 0;
    }
    if (rCust.success) printStatsLine("11b_custom_cam", rCust);
    checkCase("11_boombox_camera_and_light", ok, detail);
  }

  // 12. Multi-frame stability (Robot, 1 frame vs 2 frames)
  {
    RenderParams p1 = makeBase("12_robot_multiframe", "Robot");
    p1.frames = 1;
    p1.noSave = true;
    RenderResult r1 = executeRender(p1, registry, sharedGL.get());

    RenderParams p2 = makeBase("12_robot_multiframe", "Robot");
    p2.frames = 2;
    RenderResult r2 = executeRender(p2, registry, sharedGL.get());

    bool ok = r1.success && r2.success && r2.stats.nonBgRatio > 0.05;
    std::string detail;
    if (ok) {
      ImageDiffMetrics diff = compareImages(*r1.colorBuffer, *r2.colorBuffer, 2);
      std::ostringstream oss;
      oss << "frame1 vs frame2 RMSE=" << std::fixed << std::setprecision(4) << diff.rmse
          << ", diffPixels=" << std::setprecision(3) << (diff.diffPixelRatio * 100.0) << "%";
      detail = oss.str();
      // Multi-threaded software rasterization may have tiny pixel-tie variance on overlapping edges.
      ok = diff.sizeMatched && diff.rmse < 2.0;
    }
    if (r2.success) printStatsLine("12_robot_2frames", r2);
    checkCase("12_robot_multiframe_stability", ok, detail);
  }

  std::cout << "=== Suite Summary: " << passed << " passed, " << failed << " failed ===" << std::endl;
  return failed == 0 ? 0 : 1;
}

bool parseArgs(int argc, char **argv, RenderParams &p, bool &showHelp) {
  showHelp = false;

  auto needValue = [&](int &i, const char *opt) -> const char * {
    if (i + 1 >= argc) {
      std::cerr << "[ERROR] Option " << opt << " requires a value." << std::endl;
      return nullptr;
    }
    return argv[++i];
  };

  for (int i = 1; i < argc; i++) {
    std::string arg = argv[i];

    if (arg == "-h" || arg == "--help") {
      showHelp = true;
      return true;
    } else if (arg == "--list-models") {
      p.listModels = true;
    } else if (arg == "--list-skyboxes") {
      p.listSkyboxes = true;
    } else if (arg == "--no-save") {
      p.noSave = true;
    } else if (arg == "--verify") {
      p.verify = true;
    } else if (arg == "--run-suite") {
      p.runSuite = true;
    } else if (arg == "--assets-dir") {
      const char *v = needValue(i, arg.c_str());
      if (!v) return false;
      p.assetsDir = v;
    } else if (arg == "--shaders-dir") {
      const char *v = needValue(i, arg.c_str());
      if (!v) return false;
      p.shadersDir = v;
    } else if (arg == "-m" || arg == "--model") {
      const char *v = needValue(i, arg.c_str());
      if (!v) return false;
      p.model = v;
    } else if (arg == "--skybox") {
      const char *v = needValue(i, arg.c_str());
      if (!v) return false;
      p.skybox = v;
      p.showSkybox = (toLower(p.skybox) != "none");
    } else if (arg == "-o" || arg == "--output") {
      const char *v = needValue(i, arg.c_str());
      if (!v) return false;
      p.outputPath = v;
    } else if (arg == "--output-dir") {
      const char *v = needValue(i, arg.c_str());
      if (!v) return false;
      p.outputDir = v;
    } else if (arg == "--dump-depth") {
      const char *v = needValue(i, arg.c_str());
      if (!v) return false;
      p.dumpDepthPath = v;
    } else if (arg == "--dump-shadow") {
      const char *v = needValue(i, arg.c_str());
      if (!v) return false;
      p.dumpShadowPath = v;
    } else if (arg == "-W" || arg == "--width") {
      const char *v = needValue(i, arg.c_str());
      if (!v || !parseInt(v, p.width) || p.width <= 0) {
        std::cerr << "[ERROR] Invalid width value." << std::endl;
        return false;
      }
    } else if (arg == "-H" || arg == "--height") {
      const char *v = needValue(i, arg.c_str());
      if (!v || !parseInt(v, p.height) || p.height <= 0) {
        std::cerr << "[ERROR] Invalid height value." << std::endl;
        return false;
      }
    } else if (arg == "--frames") {
      const char *v = needValue(i, arg.c_str());
      if (!v || !parseInt(v, p.frames) || p.frames <= 0) {
        std::cerr << "[ERROR] Invalid frames value." << std::endl;
        return false;
      }
    } else if (arg == "-r" || arg == "--renderer") {
      const char *v = needValue(i, arg.c_str());
      if (!v) return false;
      std::string lv = toLower(v);
      if (lv == "software" || lv == "soft" || lv == "cpu") {
        p.rendererType = Renderer_SOFT;
      } else if (lv == "opengl" || lv == "gl") {
        p.rendererType = Renderer_OPENGL;
      } else if (lv == "vulkan" || lv == "vk") {
        p.rendererType = Renderer_Vulkan;
      } else {
        std::cerr << "[ERROR] Unknown renderer: " << v << " (expected software|opengl|vulkan)" << std::endl;
        return false;
      }
    } else if (arg == "--aa") {
      const char *v = needValue(i, arg.c_str());
      if (!v) return false;
      std::string lv = toLower(v);
      if (lv == "none") {
        p.aaType = AAType_NONE;
      } else if (lv == "msaa") {
        p.aaType = AAType_MSAA;
      } else if (lv == "fxaa") {
        p.aaType = AAType_FXAA;
      } else {
        std::cerr << "[ERROR] Unknown AA mode: " << v << " (expected none|msaa|fxaa)" << std::endl;
        return false;
      }
    } else if (arg == "--wireframe") {
      const char *v = needValue(i, arg.c_str());
      if (!v || !parseBoolFlag(v, p.wireframe)) {
        std::cerr << "[ERROR] Invalid boolean for --wireframe" << std::endl;
        return false;
      }
    } else if (arg == "--world-axis") {
      const char *v = needValue(i, arg.c_str());
      if (!v || !parseBoolFlag(v, p.worldAxis)) {
        std::cerr << "[ERROR] Invalid boolean for --world-axis" << std::endl;
        return false;
      }
    } else if (arg == "--floor") {
      const char *v = needValue(i, arg.c_str());
      if (!v || !parseBoolFlag(v, p.showFloor)) {
        std::cerr << "[ERROR] Invalid boolean for --floor" << std::endl;
        return false;
      }
    } else if (arg == "--shadow") {
      const char *v = needValue(i, arg.c_str());
      if (!v || !parseBoolFlag(v, p.shadowMap)) {
        std::cerr << "[ERROR] Invalid boolean for --shadow" << std::endl;
        return false;
      }
      p.shadowExplicit = true;
    } else if (arg == "--ibl") {
      const char *v = needValue(i, arg.c_str());
      if (!v || !parseBoolFlag(v, p.pbrIbl)) {
        std::cerr << "[ERROR] Invalid boolean for --ibl" << std::endl;
        return false;
      }
    } else if (arg == "--mipmaps") {
      const char *v = needValue(i, arg.c_str());
      if (!v || !parseBoolFlag(v, p.mipmaps)) {
        std::cerr << "[ERROR] Invalid boolean for --mipmaps" << std::endl;
        return false;
      }
    } else if (arg == "--cull-face") {
      const char *v = needValue(i, arg.c_str());
      if (!v || !parseBoolFlag(v, p.cullFace)) {
        std::cerr << "[ERROR] Invalid boolean for --cull-face" << std::endl;
        return false;
      }
    } else if (arg == "--depth-test") {
      const char *v = needValue(i, arg.c_str());
      if (!v || !parseBoolFlag(v, p.depthTest)) {
        std::cerr << "[ERROR] Invalid boolean for --depth-test" << std::endl;
        return false;
      }
    } else if (arg == "--reverse-z") {
      const char *v = needValue(i, arg.c_str());
      if (!v || !parseBoolFlag(v, p.reverseZ)) {
        std::cerr << "[ERROR] Invalid boolean for --reverse-z" << std::endl;
        return false;
      }
    } else if (arg == "--light") {
      const char *v = needValue(i, arg.c_str());
      if (!v || !parseBoolFlag(v, p.showLight)) {
        std::cerr << "[ERROR] Invalid boolean for --light" << std::endl;
        return false;
      }
    } else if (arg == "--clear-color") {
      const char *v = needValue(i, arg.c_str());
      if (!v || !parseVec4(v, p.clearColor)) {
        std::cerr << "[ERROR] Invalid --clear-color (expected r,g,b,a)" << std::endl;
        return false;
      }
    } else if (arg == "--ambient") {
      const char *v = needValue(i, arg.c_str());
      if (!v || !parseVec3(v, p.ambientColor)) {
        std::cerr << "[ERROR] Invalid --ambient (expected r,g,b)" << std::endl;
        return false;
      }
    } else if (arg == "--light-color") {
      const char *v = needValue(i, arg.c_str());
      if (!v || !parseVec3(v, p.pointLightColor)) {
        std::cerr << "[ERROR] Invalid --light-color (expected r,g,b)" << std::endl;
        return false;
      }
    } else if (arg == "--light-angle") {
      const char *v = needValue(i, arg.c_str());
      if (!v || !parseFloat(v, p.lightAngleDeg)) {
        std::cerr << "[ERROR] Invalid --light-angle" << std::endl;
        return false;
      }
      p.lightPosExplicit = false;
    } else if (arg == "--light-pos") {
      const char *v = needValue(i, arg.c_str());
      if (!v || !parseVec3(v, p.pointLightPosition)) {
        std::cerr << "[ERROR] Invalid --light-pos (expected x,y,z)" << std::endl;
        return false;
      }
      p.lightPosExplicit = true;
    } else if (arg == "--eye") {
      const char *v = needValue(i, arg.c_str());
      if (!v || !parseVec3(v, p.eye)) {
        std::cerr << "[ERROR] Invalid --eye (expected x,y,z)" << std::endl;
        return false;
      }
      p.cameraPoseExplicit = true;
    } else if (arg == "--center") {
      const char *v = needValue(i, arg.c_str());
      if (!v || !parseVec3(v, p.center)) {
        std::cerr << "[ERROR] Invalid --center (expected x,y,z)" << std::endl;
        return false;
      }
      p.cameraPoseExplicit = true;
    } else if (arg == "--up") {
      const char *v = needValue(i, arg.c_str());
      if (!v || !parseVec3(v, p.up)) {
        std::cerr << "[ERROR] Invalid --up (expected x,y,z)" << std::endl;
        return false;
      }
      p.cameraPoseExplicit = true;
    } else if (arg == "--fov") {
      const char *v = needValue(i, arg.c_str());
      if (!v || !parseFloat(v, p.fovDeg) || p.fovDeg <= 1.f || p.fovDeg >= 179.f) {
        std::cerr << "[ERROR] Invalid --fov (expected degrees in (1, 179))" << std::endl;
        return false;
      }
    } else if (arg == "--near") {
      const char *v = needValue(i, arg.c_str());
      if (!v || !parseFloat(v, p.nearPlane) || p.nearPlane <= 0.f) {
        std::cerr << "[ERROR] Invalid --near" << std::endl;
        return false;
      }
    } else if (arg == "--far") {
      const char *v = needValue(i, arg.c_str());
      if (!v || !parseFloat(v, p.farPlane) || p.farPlane <= 0.f) {
        std::cerr << "[ERROR] Invalid --far" << std::endl;
        return false;
      }
    } else if (arg == "--orbit-rotate") {
      const char *v = needValue(i, arg.c_str());
      if (!v || !parseVec2(v, p.orbitRotate)) {
        std::cerr << "[ERROR] Invalid --orbit-rotate (expected dx,dy)" << std::endl;
        return false;
      }
      p.hasOrbitRotate = true;
    } else if (arg == "--orbit-pan") {
      const char *v = needValue(i, arg.c_str());
      if (!v || !parseVec2(v, p.orbitPan)) {
        std::cerr << "[ERROR] Invalid --orbit-pan (expected dx,dy)" << std::endl;
        return false;
      }
      p.hasOrbitPan = true;
    } else if (arg == "--orbit-zoom") {
      const char *v = needValue(i, arg.c_str());
      if (!v || !parseFloat(v, p.orbitZoom)) {
        std::cerr << "[ERROR] Invalid --orbit-zoom" << std::endl;
        return false;
      }
      p.hasOrbitZoom = true;
    } else if (arg == "--min-coverage") {
      const char *v = needValue(i, arg.c_str());
      float f = 0.f;
      if (!v || !parseFloat(v, f) || f < 0.f || f > 1.f) {
        std::cerr << "[ERROR] Invalid --min-coverage (expected [0, 1])" << std::endl;
        return false;
      }
      p.minCoverage = static_cast<double>(f);
    } else if (arg == "--compare") {
      const char *v = needValue(i, arg.c_str());
      if (!v) return false;
      p.comparePath = v;
    } else if (arg == "--diff-output") {
      const char *v = needValue(i, arg.c_str());
      if (!v) return false;
      p.diffOutputPath = v;
    } else if (arg == "--max-rmse") {
      const char *v = needValue(i, arg.c_str());
      float f = 0.f;
      if (!v || !parseFloat(v, f) || f < 0.f) {
        std::cerr << "[ERROR] Invalid --max-rmse" << std::endl;
        return false;
      }
      p.maxRmse = static_cast<double>(f);
    } else if (arg == "--log-level") {
      const char *v = needValue(i, arg.c_str());
      if (!v) return false;
      std::string lv = toLower(v);
      if (lv == "info") p.logLevel = LOG_INFO;
      else if (lv == "debug") p.logLevel = LOG_DEBUG;
      else if (lv == "warn" || lv == "warning") p.logLevel = LOG_WARNING;
      else if (lv == "error") p.logLevel = LOG_ERROR;
      else {
        std::cerr << "[ERROR] Unknown log level: " << v << std::endl;
        return false;
      }
    } else {
      std::cerr << "[ERROR] Unknown argument: " << arg << " (use --help for usage)" << std::endl;
      return false;
    }
  }

  return true;
}

}  // namespace

int main(int argc, char **argv) {
  RenderParams params;
  bool showHelp = false;
  if (!parseArgs(argc, argv, params, showHelp)) {
    return 2;
  }
  if (showHelp) {
    printUsage(argv[0]);
    return 0;
  }

  Logger::setLogLevel(params.logLevel);

  AssetRegistry registry;
  if (!registry.load(params.assetsDir, params.shadersDir)) {
    return 1;
  }

  if (params.listModels || params.listSkyboxes) {
    if (params.listModels) {
      std::cout << "Available models (" << registry.models.size() << "):" << std::endl;
      for (const auto &kv : registry.models) {
        std::cout << "  - " << kv.first << " (" << kv.second << ")" << std::endl;
      }
    }
    if (params.listSkyboxes) {
      std::cout << "Available skyboxes (" << registry.skyboxes.size() << "):" << std::endl;
      for (const auto &kv : registry.skyboxes) {
        std::cout << "  - " << kv.first << " (" << kv.second << ")" << std::endl;
      }
    }
    return 0;
  }

  if (params.runSuite) {
    return runFunctionalSuite(params, registry);
  }

  // Single render mode
  RenderResult res = executeRender(params, registry);
  if (!res.success) {
    std::cerr << "[ERROR] Render failed: " << res.errorMsg << std::endl;
    return 1;
  }

  std::cout << "Rendered model=" << params.model
            << " renderer=" << rendererNameStr(params.rendererType)
            << " aa=" << aaNameStr(params.aaType);
  if (!params.noSave && !params.outputPath.empty()) {
    std::cout << " -> " << params.outputPath;
  }
  std::cout << std::endl;
  printStatsLine("RESULT", res);

  int exitCode = 0;

  if (params.verify) {
    bool valid = (res.stats.width == static_cast<size_t>(params.width) &&
                  res.stats.height == static_cast<size_t>(params.height) &&
                  res.stats.nonBgRatio >= params.minCoverage);
    if (valid) {
      std::cout << "[VERIFY PASS] coverage=" << std::fixed << std::setprecision(2)
                << (res.stats.nonBgRatio * 100.0) << "% >= " << (params.minCoverage * 100.0) << "%"
                << std::endl;
    } else {
      std::cerr << "[VERIFY FAIL] coverage=" << std::fixed << std::setprecision(2)
                << (res.stats.nonBgRatio * 100.0) << "% < " << (params.minCoverage * 100.0) << "%"
                << std::endl;
      exitCode = 1;
    }
  }

  if (!params.comparePath.empty()) {
    auto refImg = ImageUtils::readImageRGBA(params.comparePath);
    if (!refImg) {
      std::cerr << "[COMPARE FAIL] Could not load reference image: " << params.comparePath << std::endl;
      return 1;
    }
    // Flip rendered buffer from OpenGL bottom-up to top-down to match PNG on disk.
    auto renderedTopDown = flipVertical(*res.colorBuffer);
    std::shared_ptr<Buffer<RGBA>> diffVis;
    ImageDiffMetrics diff = compareImages(*renderedTopDown,
                                          *refImg,
                                          2,
                                          params.diffOutputPath.empty() ? nullptr : &diffVis);
    if (!diff.sizeMatched) {
      std::cerr << "[COMPARE FAIL] Dimension mismatch: rendered=" << renderedTopDown->getWidth() << "x"
                << renderedTopDown->getHeight() << " vs ref=" << refImg->getWidth() << "x"
                << refImg->getHeight() << std::endl;
      return 1;
    }

    std::cout << "[COMPARE] vs " << params.comparePath
              << " | RMSE=" << std::fixed << std::setprecision(3) << diff.rmse
              << " | MAE=" << std::setprecision(3) << diff.mae
              << " | PSNR=" << std::setprecision(2) << diff.psnr << "dB"
              << " | maxDiff=" << diff.maxChannelDiff
              << " | diffPixels=" << diff.diffPixels << " ("
              << std::setprecision(2) << (diff.diffPixelRatio * 100.0) << "%)"
              << std::endl;

    if (diffVis && !params.diffOutputPath.empty()) {
      ensureParentDirExists(params.diffOutputPath);
      ImageUtils::writeImage(params.diffOutputPath.c_str(),
                             static_cast<int>(diffVis->getWidth()),
                             static_cast<int>(diffVis->getHeight()),
                             4,
                             diffVis->getRawDataPtr(),
                             static_cast<int>(diffVis->getWidth()) * 4,
                             false);
    }

    if (params.maxRmse >= 0.0 && diff.rmse > params.maxRmse) {
      std::cerr << "[COMPARE FAIL] RMSE " << diff.rmse << " exceeded --max-rmse " << params.maxRmse << std::endl;
      exitCode = 1;
    }
  }

  return exitCode;
}
