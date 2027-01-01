/*
 * SoftGLRender
 * @author 	: keith@robot9.me
 *
 */

#include <cstdint>
#include "Environment.h"
#include "Base/FileUtils.h"
#include "Base/HashUtils.h"
#include "Base/Logger.h"
#include "ModelLoader.h"
#include "Render/Software/TextureSoft.h"

namespace SoftGL {
namespace View {

const std::string IBL_TEX_CACHE_DIR = "./cache/IBL/";

struct LookAtParam {
  glm::vec3 eye;
  glm::vec3 center;
  glm::vec3 up;
};

bool IBLGenerator::convertEquirectangular(const std::function<bool(ShaderProgram &program)> &shaderFunc,
                                          const std::shared_ptr<Texture> &texIn,
                                          std::shared_ptr<Texture> &texOut) {
  texOut->tag = texIn->tag + ".cubeMap";
  if (loadFromCache(texOut)) {
    return true;
  }
  auto ctx = std::make_shared<CubeRenderContext>();
  if (!createCubeRenderContext(*ctx, shaderFunc, texIn, MaterialTexType_EQUIRECTANGULAR)) {
    LOGE("create render context failed");
    return false;
  }
  contextCache_.push_back(ctx);

  drawCubeFaces(*ctx, texOut->width, texOut->height, texOut);
  storeToCache(texOut);
  return true;
}

bool IBLGenerator::generateIrradianceMap(const std::function<bool(ShaderProgram &program)> &shaderFunc,
                                         const std::shared_ptr<Texture> &texIn,
                                         std::shared_ptr<Texture> &texOut) {
  texOut->tag = texIn->tag + ".irradianceMap";
  if (loadFromCache(texOut)) {
    return true;
  }
  auto ctx = std::make_shared<CubeRenderContext>();
  if (!createCubeRenderContext(*ctx, shaderFunc, texIn, MaterialTexType_CUBE)) {
    LOGE("create render context failed");
    return false;
  }
  contextCache_.push_back(ctx);

  drawCubeFaces(*ctx, texOut->width, texOut->height, texOut);
  storeToCache(texOut);
  return true;
}

bool IBLGenerator::generatePrefilterMap(const std::function<bool(ShaderProgram &program)> &shaderFunc,
                                        const std::shared_ptr<Texture> &texIn,
                                        std::shared_ptr<Texture> &texOut) {
  texOut->tag = texIn->tag + ".prefilterMap";
  if (loadFromCache(texOut)) {
    return true;
  }
  auto ctx = std::make_shared<CubeRenderContext>();
  if (!createCubeRenderContext(*ctx, shaderFunc, texIn, MaterialTexType_CUBE)) {
    LOGE("create render context failed");
    return false;
  }
  contextCache_.push_back(ctx);

  auto uniformsBlockPrefilter = renderer_->createUniformBlock("UniformsPrefilter", sizeof(UniformsIBLPrefilter));
  ctx->shaderResources->blocks[UniformBlock_IBLPrefilter] = uniformsBlockPrefilter;

  UniformsIBLPrefilter uniformsPrefilter{};
  for (int level = 0; level < kPrefilterMaxMipLevels; level++) {
    drawCubeFaces(*ctx, texOut->getLevelWidth(level), texOut->getLevelHeight(level), texOut, level, [&]() {
      uniformsPrefilter.u_srcResolution = static_cast<float>(texIn->width);
      uniformsPrefilter.u_roughness = static_cast<float>(level) / static_cast<float>(kPrefilterMaxMipLevels - 1);
      uniformsBlockPrefilter->setData(&uniformsPrefilter, sizeof(UniformsIBLPrefilter));
    });
  }
  storeToCache(texOut);
  return true;
}

bool IBLGenerator::createCubeRenderContext(CubeRenderContext &ctx,
                                           const std::function<bool(ShaderProgram &program)> &shaderFunc,
                                           const std::shared_ptr<Texture> &texIn,
                                           MaterialTexType texType) {
  ctx.camera.setPerspective(glm::radians(90.f), 1.f, 0.1f, 10.f);

  MeshData cubeMesh;
  ModelLoader::loadCubeMesh(cubeMesh);

  ctx.fbo = renderer_->createFrameBuffer(true);
  ctx.vao = renderer_->createVertexArrayObject(cubeMesh.makeVertexArray());

  std::set<std::string> shaderDefines;
  if (const char *def = Material::samplerDefine(texType)) {
    shaderDefines.insert(def);
  }
  auto program = renderer_->createShaderProgram();
  program->addDefines(shaderDefines);
  if (!shaderFunc(*program)) {
    LOGE("create shader program failed");
    return false;
  }
  ctx.shaderProgram = program;
  ctx.shaderResources = std::make_shared<ShaderResources>();

  const char *samplerName = Material::samplerName(texType);
  auto uniform = renderer_->createUniformSampler(samplerName, *texIn);
  uniform->setTexture(texIn);
  ctx.shaderResources->samplers[texType] = uniform;

  ctx.uniformsBlockModel = renderer_->createUniformBlock("UniformsModel", sizeof(UniformsModel));
  ctx.shaderResources->blocks[UniformBlock_Model] = ctx.uniformsBlockModel;

  ctx.pipelineStates = renderer_->createPipelineStates({});
  return true;
}

void IBLGenerator::drawCubeFaces(CubeRenderContext &ctx, uint32_t width, uint32_t height,
                                 std::shared_ptr<Texture> &texOut, uint32_t texOutLevel,
                                 const std::function<void()> &beforeDraw) {
  static const LookAtParam captureViews[] = {
      {glm::vec3(0.0f, 0.0f, 0.0f), glm::vec3(1.0f, 0.0f, 0.0f), glm::vec3(0.0f, -1.0f, 0.0f)},
      {glm::vec3(0.0f, 0.0f, 0.0f), glm::vec3(-1.0f, 0.0f, 0.0f), glm::vec3(0.0f, -1.0f, 0.0f)},
      {glm::vec3(0.0f, 0.0f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f), glm::vec3(0.0f, 0.0f, 1.0f)},
      {glm::vec3(0.0f, 0.0f, 0.0f), glm::vec3(0.0f, -1.0f, 0.0f), glm::vec3(0.0f, 0.0f, -1.0f)},
      {glm::vec3(0.0f, 0.0f, 0.0f), glm::vec3(0.0f, 0.0f, 1.0f), glm::vec3(0.0f, -1.0f, 0.0f)},
      {glm::vec3(0.0f, 0.0f, 0.0f), glm::vec3(0.0f, 0.0f, -1.0f), glm::vec3(0.0f, -1.0f, 0.0f)},
  };

  UniformsModel uniformsModel{};
  glm::mat4 modelMatrix(1.f);

  for (int i = 0; i < 6; i++) {
    const auto &param = captureViews[i];
    ctx.camera.lookAt(param.eye, param.center, param.up);

    glm::mat4 viewMatrix = glm::mat3(ctx.camera.viewMatrix());
    uniformsModel.u_modelViewProjectionMatrix = ctx.camera.projectionMatrix() * viewMatrix * modelMatrix;
    ctx.uniformsBlockModel->setData(&uniformsModel, sizeof(UniformsModel));

    if (beforeDraw) {
      beforeDraw();
    }

    ctx.fbo->setColorAttachment(texOut, CubeMapFace(TEXTURE_CUBE_MAP_POSITIVE_X + i), texOutLevel);

    ClearStates clearStates{};
    clearStates.colorFlag = true;

    renderer_->beginRenderPass(ctx.fbo, clearStates);
    renderer_->setViewPort(0, 0, width, height);
    renderer_->setVertexArrayObject(ctx.vao);
    renderer_->setShaderProgram(ctx.shaderProgram);
    renderer_->setShaderResources(ctx.shaderResources);
    renderer_->setPipelineStates(ctx.pipelineStates);
    renderer_->draw();
    renderer_->endRenderPass();
  }
}

std::string IBLGenerator::getTextureHashKey(const std::shared_ptr<Texture> &tex) {
  return HashUtils::getHashMD5(tex->tag + std::to_string(tex->width) + std::to_string(tex->height));
}

std::string IBLGenerator::getCacheFilePath(const std::string &hashKey) {
  return IBL_TEX_CACHE_DIR + hashKey + ".tex";
}

bool IBLGenerator::loadFromCache(std::shared_ptr<Texture> &tex) {
  if (renderer_->type() != Renderer_SOFT) {
    return false;
  }

  auto cacheFilePath = getCacheFilePath(getTextureHashKey(tex));
  if (!FileUtils::exists(cacheFilePath)) {
    return false;
  }
  if (tex->format == TextureFormat_RGBA8) {
    auto *texSoft = dynamic_cast<TextureSoft<RGBA> *>(tex.get());
    return texSoft && texSoft->loadFromFile(cacheFilePath.c_str());
  } else {
    auto *texSoft = dynamic_cast<TextureSoft<float> *>(tex.get());
    return texSoft && texSoft->loadFromFile(cacheFilePath.c_str());
  }
}

void IBLGenerator::storeToCache(std::shared_ptr<Texture> &tex) {
  if (renderer_->type() != Renderer_SOFT) {
    return;
  }

  FileUtils::createDirectories(IBL_TEX_CACHE_DIR);
  auto cacheFilePath = getCacheFilePath(getTextureHashKey(tex));
  if (tex->format == TextureFormat_RGBA8) {
    auto *texSoft = dynamic_cast<TextureSoft<RGBA> *>(tex.get());
    if (texSoft) {
      texSoft->storeToFile(cacheFilePath.c_str());
    }
  } else {
    auto *texSoft = dynamic_cast<TextureSoft<float> *>(tex.get());
    if (texSoft) {
      texSoft->storeToFile(cacheFilePath.c_str());
    }
  }
}

}  // namespace View
}  // namespace SoftGL
