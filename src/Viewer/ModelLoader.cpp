/*
 * SoftGLRender
 * @author 	: keith@robot9.me
 *
 */

#include <cstdint>
#include "ModelLoader.h"

#include <algorithm>
#include <set>
#include <thread>
#include <assimp/Importer.hpp>
#include <assimp/postprocess.h>
#include <assimp/GltfMaterial.h>

#include "Base/ImageUtils.h"
#include "Base/Logger.h"
#include "Base/StringUtils.h"
#include "Base/ThreadPool.h"
#include "Cube.h"

namespace SoftGL {
namespace View {

ModelLoader::ModelLoader(Config &config) : config_(config) {
  loadWorldAxis();
  loadLights();
  loadFloor();
}

void ModelLoader::loadCubeMesh(MeshData &mesh) {
  const float *cubeVertexes = Cube::getCubeVertexes();

  mesh.vertexes.clear();
  mesh.indices.clear();
  mesh.primitiveType = Primitive_TRIANGLE;
  mesh.primitiveCnt = 12;
  mesh.vertexes.reserve(36);
  mesh.indices.reserve(36);

  for (int i = 0; i < 12; i++) {
    for (int j = 0; j < 3; j++) {
      Vertex vertex{};
      vertex.a_position.x = cubeVertexes[i * 9 + j * 3 + 0];
      vertex.a_position.y = cubeVertexes[i * 9 + j * 3 + 1];
      vertex.a_position.z = cubeVertexes[i * 9 + j * 3 + 2];
      mesh.vertexes.push_back(vertex);
      mesh.indices.push_back(i * 3 + j);
    }
  }
  mesh.markVertexesDirty();
}

void ModelLoader::loadWorldAxis() {
  float axisY = -0.01f;
  int idx = 0;
  for (int i = -16; i <= 16; i++) {
    scene_.worldAxis.vertexes.push_back({glm::vec3(-3.2f, axisY, 0.2f * static_cast<float>(i))});
    scene_.worldAxis.vertexes.push_back({glm::vec3(3.2f, axisY, 0.2f * static_cast<float>(i))});
    scene_.worldAxis.indices.push_back(idx++);
    scene_.worldAxis.indices.push_back(idx++);

    scene_.worldAxis.vertexes.push_back({glm::vec3(0.2f * static_cast<float>(i), axisY, -3.2f)});
    scene_.worldAxis.vertexes.push_back({glm::vec3(0.2f * static_cast<float>(i), axisY, 3.2f)});
    scene_.worldAxis.indices.push_back(idx++);
    scene_.worldAxis.indices.push_back(idx++);
  }

  scene_.worldAxis.primitiveType = Primitive_LINE;
  scene_.worldAxis.primitiveCnt = scene_.worldAxis.indices.size() / 2;
  scene_.worldAxis.material = std::make_shared<Material>();
  scene_.worldAxis.material->shadingModel = Shading_BaseColor;
  scene_.worldAxis.material->baseColor = glm::vec4(0.25f, 0.25f, 0.25f, 1.f);
  scene_.worldAxis.material->lineWidth = 1.f;
}

void ModelLoader::loadLights() {
  scene_.pointLight.primitiveType = Primitive_POINT;
  scene_.pointLight.primitiveCnt = 1;
  scene_.pointLight.vertexes.resize(scene_.pointLight.primitiveCnt);
  scene_.pointLight.indices.resize(scene_.pointLight.primitiveCnt);

  scene_.pointLight.vertexes[0] = {config_.pointLightPosition};
  scene_.pointLight.indices[0] = 0;
  scene_.pointLight.material = std::make_shared<Material>();
  scene_.pointLight.material->shadingModel = Shading_BaseColor;
  scene_.pointLight.material->baseColor = glm::vec4(config_.pointLightColor, 1.f);
  scene_.pointLight.material->pointSize = 10.f;
}

void ModelLoader::loadFloor() {
  float floorY = 0.01f;
  float floorSize = 2.0f;
  scene_.floor.vertexes.push_back({glm::vec3(-floorSize, floorY, floorSize), glm::vec2(0.f, 1.f),
                                   glm::vec3(0.f, 1.f, 0.f)});
  scene_.floor.vertexes.push_back({glm::vec3(-floorSize, floorY, -floorSize), glm::vec2(0.f, 0.f),
                                   glm::vec3(0.f, 1.f, 0.f)});
  scene_.floor.vertexes.push_back({glm::vec3(floorSize, floorY, -floorSize), glm::vec2(1.f, 0.f),
                                   glm::vec3(0.f, 1.f, 0.f)});
  scene_.floor.vertexes.push_back({glm::vec3(floorSize, floorY, floorSize), glm::vec2(1.f, 1.f),
                                   glm::vec3(0.f, 1.f, 0.f)});
  scene_.floor.indices = {0, 2, 1, 0, 3, 2};

  scene_.floor.primitiveType = Primitive_TRIANGLE;
  scene_.floor.primitiveCnt = 2;

  scene_.floor.material = std::make_shared<Material>();
  scene_.floor.material->shadingModel = Shading_BlinnPhong;
  scene_.floor.material->baseColor = glm::vec4(1.0f);
  scene_.floor.material->doubleSided = true;

  scene_.floor.aabb = BoundingBox(glm::vec3(-2, 0, -2), glm::vec3(2, 0, 2));
}

bool ModelLoader::loadSkybox(const std::string &filepath) {
  std::lock_guard<std::mutex> lk(modelLoadMutex_);
  if (filepath.empty()) {
    return false;
  }
  if (scene_.skybox.primitiveCnt == 0) {
    loadCubeMesh(scene_.skybox);
  }

  auto it = skyboxMaterialCache_.find(filepath);
  if (it != skyboxMaterialCache_.end()) {
    scene_.skybox.material = it->second;
    return true;
  }

  LOGD("load skybox, path: %s", filepath.c_str());
  auto material = std::make_shared<Material>();
  material->shadingModel = Shading_Skybox;

  std::vector<std::shared_ptr<Buffer<RGBA>>> skyboxTex;
  if (StringUtils::endsWith(filepath, "/") || StringUtils::endsWith(filepath, "\\")) {
    static const char *kFaceNames[6] = {"right.jpg", "left.jpg", "top.jpg",
                                        "bottom.jpg", "front.jpg", "back.jpg"};
    skyboxTex.resize(6);

    {
      ThreadPool pool(6);
      for (int face = 0; face < 6; face++) {
        std::string facePath = filepath + kFaceNames[face];
        pool.pushTask([this, face, facePath, &skyboxTex](size_t) {
          skyboxTex[face] = loadTextureFile(facePath);
        });
      }
      pool.waitTasksFinish();
    }

    for (int face = 0; face < 6; face++) {
      if (!skyboxTex[face]) {
        LOGE("loadSkybox failed: missing face %s in %s", kFaceNames[face], filepath.c_str());
        return false;
      }
    }

    auto &texData = material->textureData[MaterialTexType_CUBE];
    texData.tag = filepath;
    texData.width = skyboxTex[0]->getWidth();
    texData.height = skyboxTex[0]->getHeight();
    texData.data = std::move(skyboxTex);
    texData.wrapModeU = Wrap_CLAMP_TO_EDGE;
    texData.wrapModeV = Wrap_CLAMP_TO_EDGE;
    texData.wrapModeW = Wrap_CLAMP_TO_EDGE;
  } else {
    auto tex = loadTextureFile(filepath);
    if (!tex) {
      LOGE("loadSkybox failed: cannot load %s", filepath.c_str());
      return false;
    }

    auto &texData = material->textureData[MaterialTexType_EQUIRECTANGULAR];
    texData.tag = filepath;
    texData.width = tex->getWidth();
    texData.height = tex->getHeight();
    texData.data = {std::move(tex)};
    texData.wrapModeU = Wrap_CLAMP_TO_EDGE;
    texData.wrapModeV = Wrap_CLAMP_TO_EDGE;
    texData.wrapModeW = Wrap_CLAMP_TO_EDGE;
  }

  skyboxMaterialCache_[filepath] = material;
  scene_.skybox.material = material;
  return true;
}

bool ModelLoader::loadModel(const std::string &filepath) {
  std::lock_guard<std::mutex> lk(modelLoadMutex_);
  if (filepath.empty()) {
    return false;
  }

  auto it = modelCache_.find(filepath);
  if (it != modelCache_.end()) {
    scene_.model = it->second;
    return true;
  }

  LOGD("load model, path: %s", filepath.c_str());

  Assimp::Importer importer;
  const aiScene *aiScenePtr = importer.ReadFile(filepath,
                                                aiProcess_Triangulate |
                                                    aiProcess_CalcTangentSpace |
                                                    aiProcess_FlipUVs |
                                                    aiProcess_GenBoundingBoxes);
  if (!aiScenePtr || (aiScenePtr->mFlags & AI_SCENE_FLAGS_INCOMPLETE) || !aiScenePtr->mRootNode) {
    LOGE("ModelLoader::loadModel, description: %s", importer.GetErrorString());
    return false;
  }

  auto model = std::make_shared<Model>();
  size_t slashPos = filepath.find_last_of("/\\");
  model->resourcePath = (slashPos == std::string::npos) ? "." : filepath.substr(0, slashPos);

  // Preload textures in parallel
  preloadTextureFiles(aiScenePtr, model->resourcePath);

  // Build shared material list once per Assimp material index
  model->materials.resize(aiScenePtr->mNumMaterials);
  for (unsigned int i = 0; i < aiScenePtr->mNumMaterials; i++) {
    model->materials[i] = buildMaterial(aiScenePtr->mMaterials[i], model->resourcePath);
  }

  glm::mat4 identity(1.f);
  if (!processNode(aiScenePtr->mRootNode, aiScenePtr, *model, model->rootNode, identity)) {
    LOGE("ModelLoader::loadModel, process node failed.");
    return false;
  }

  model->centeredTransform = adjustModelCenter(model->rootAABB);

  // Only publish to cache and active scene after loading completely succeeds
  modelCache_[filepath] = model;
  scene_.model = model;
  return true;
}

std::shared_ptr<Material> ModelLoader::buildMaterial(const aiMaterial *ai_material, const std::string &resDir) {
  auto mat = std::make_shared<Material>();
  mat->baseColor = glm::vec4(1.f);
  mat->alphaMode = Alpha_Opaque;
  mat->doubleSided = false;
  mat->shadingModel = Shading_BlinnPhong;

  if (!ai_material) {
    return mat;
  }

  // alpha mode
  aiString alphaMode;
  if (ai_material->Get(AI_MATKEY_GLTF_ALPHAMODE, alphaMode) == aiReturn_SUCCESS) {
    if (aiString("BLEND") == alphaMode) {
      mat->alphaMode = Alpha_Blend;
    }
  }

  // double sided
  bool doubleSide = false;
  if (ai_material->Get(AI_MATKEY_TWOSIDED, doubleSide) == aiReturn_SUCCESS) {
    mat->doubleSided = doubleSide;
  }

  // shading model
  aiShadingMode shadingMode;
  if (ai_material->Get(AI_MATKEY_SHADING_MODEL, shadingMode) == aiReturn_SUCCESS) {
    if (aiShadingMode_PBR_BRDF == shadingMode) {
      mat->shadingModel = Shading_PBR;
    }
  }

  for (int i = 0; i <= AI_TEXTURE_TYPE_MAX; i++) {
    processMaterialTextures(ai_material, static_cast<aiTextureType>(i), resDir, *mat);
  }

  return mat;
}

bool ModelLoader::processNode(const aiNode *ai_node,
                              const aiScene *ai_scene,
                              Model &outModel,
                              ModelNode &outNode,
                              const glm::mat4 &parentTransform) {
  if (!ai_node) {
    return false;
  }

  outNode.transform = convertMatrix(ai_node->mTransformation);
  glm::mat4 currTransform = parentTransform * outNode.transform;

  outNode.meshes.reserve(ai_node->mNumMeshes);
  for (size_t i = 0; i < ai_node->mNumMeshes; i++) {
    const aiMesh *meshPtr = ai_scene->mMeshes[ai_node->mMeshes[i]];
    if (meshPtr) {
      MeshData mesh;
      if (processMesh(meshPtr, outModel, mesh)) {
        outModel.meshCnt++;
        outModel.primitiveCnt += mesh.primitiveCnt;
        outModel.vertexCnt += mesh.vertexes.size();

        auto bounds = mesh.aabb.transform(currTransform);
        outModel.rootAABB.merge(bounds);

        outNode.meshes.push_back(std::move(mesh));
      }
    }
  }

  outNode.children.reserve(ai_node->mNumChildren);
  for (size_t i = 0; i < ai_node->mNumChildren; i++) {
    ModelNode childNode;
    if (processNode(ai_node->mChildren[i], ai_scene, outModel, childNode, currTransform)) {
      outNode.children.push_back(std::move(childNode));
    }
  }
  return true;
}

bool ModelLoader::processMesh(const aiMesh *ai_mesh, const Model &model, MeshData &outMesh) {
  std::vector<Vertex> vertexes;
  std::vector<int32_t> indices;
  vertexes.reserve(ai_mesh->mNumVertices);
  indices.reserve(ai_mesh->mNumFaces * 3);

  for (size_t i = 0; i < ai_mesh->mNumVertices; i++) {
    Vertex vertex{};
    if (ai_mesh->HasPositions()) {
      vertex.a_position.x = ai_mesh->mVertices[i].x;
      vertex.a_position.y = ai_mesh->mVertices[i].y;
      vertex.a_position.z = ai_mesh->mVertices[i].z;
    }
    if (ai_mesh->HasTextureCoords(0)) {
      vertex.a_texCoord.x = ai_mesh->mTextureCoords[0][i].x;
      vertex.a_texCoord.y = ai_mesh->mTextureCoords[0][i].y;
    } else {
      vertex.a_texCoord = glm::vec2(0.0f, 0.0f);
    }
    if (ai_mesh->HasNormals()) {
      vertex.a_normal.x = ai_mesh->mNormals[i].x;
      vertex.a_normal.y = ai_mesh->mNormals[i].y;
      vertex.a_normal.z = ai_mesh->mNormals[i].z;
    }
    if (ai_mesh->HasTangentsAndBitangents()) {
      vertex.a_tangent.x = ai_mesh->mTangents[i].x;
      vertex.a_tangent.y = ai_mesh->mTangents[i].y;
      vertex.a_tangent.z = ai_mesh->mTangents[i].z;
    }
    vertexes.push_back(vertex);
  }

  for (size_t i = 0; i < ai_mesh->mNumFaces; i++) {
    const aiFace &face = ai_mesh->mFaces[i];
    if (face.mNumIndices != 3) {
      LOGE("ModelLoader::processMesh, mesh not transformed to triangle mesh.");
      return false;
    }
    for (size_t j = 0; j < face.mNumIndices; ++j) {
      indices.push_back(static_cast<int32_t>(face.mIndices[j]));
    }
  }

  // Reuse shared material by index instead of cloning per mesh
  if (ai_mesh->mMaterialIndex < model.materials.size() && model.materials[ai_mesh->mMaterialIndex]) {
    outMesh.material = model.materials[ai_mesh->mMaterialIndex];
  } else {
    outMesh.material = std::make_shared<Material>();
    outMesh.material->shadingModel = Shading_BlinnPhong;
  }

  outMesh.primitiveType = Primitive_TRIANGLE;
  outMesh.primitiveCnt = ai_mesh->mNumFaces;
  outMesh.vertexes = std::move(vertexes);
  outMesh.indices = std::move(indices);
  outMesh.aabb = convertBoundingBox(ai_mesh->mAABB);
  return true;
}

void ModelLoader::processMaterialTextures(const aiMaterial *ai_material,
                                          aiTextureType textureType,
                                          const std::string &resDir,
                                          Material &material) {
  unsigned int texCount = ai_material->GetTextureCount(textureType);
  if (texCount == 0) {
    return;
  }
  for (unsigned int i = 0; i < texCount; i++) {
    aiTextureMapMode texMapMode[2] = {aiTextureMapMode_Wrap, aiTextureMapMode_Wrap};
    aiString texPath;
    aiReturn retStatus = ai_material->GetTexture(textureType, i, &texPath,
                                                 nullptr, nullptr, nullptr, nullptr,
                                                 &texMapMode[0]);
    if (retStatus != aiReturn_SUCCESS || texPath.length == 0) {
      LOGW("load texture type=%d, index=%u failed with return value=%d", textureType, i, retStatus);
      continue;
    }

    MaterialTexType texType = MaterialTexType_NONE;
    switch (textureType) {
      case aiTextureType_BASE_COLOR:
      case aiTextureType_DIFFUSE:
        texType = MaterialTexType_ALBEDO;
        break;
      case aiTextureType_NORMALS:
        texType = MaterialTexType_NORMAL;
        break;
      case aiTextureType_EMISSIVE:
        texType = MaterialTexType_EMISSIVE;
        break;
      case aiTextureType_LIGHTMAP:
        texType = MaterialTexType_AMBIENT_OCCLUSION;
        break;
      case aiTextureType_UNKNOWN:
        texType = MaterialTexType_METAL_ROUGHNESS;
        break;
      default:
        continue;
    }

    std::string absolutePath = resDir + "/" + texPath.C_Str();
    auto buffer = loadTextureFile(absolutePath);
    if (buffer) {
      auto &texData = material.textureData[texType];
      texData.tag = absolutePath;
      texData.width = buffer->getWidth();
      texData.height = buffer->getHeight();
      texData.data = {buffer};
      texData.wrapModeU = convertTexWrapMode(texMapMode[0]);
      texData.wrapModeV = convertTexWrapMode(texMapMode[1]);
    } else {
      LOGE("load texture failed: %s, path: %s", Material::materialTexTypeStr(texType), absolutePath.c_str());
    }
  }
}

glm::mat4 ModelLoader::convertMatrix(const aiMatrix4x4 &m) {
  glm::mat4 ret;
  for (int i = 0; i < 4; i++) {
    for (int j = 0; j < 4; j++) {
      ret[j][i] = m[i][j];
    }
  }
  return ret;
}

BoundingBox ModelLoader::convertBoundingBox(const aiAABB &aabb) {
  BoundingBox ret{};
  ret.min = glm::vec3(aabb.mMin.x, aabb.mMin.y, aabb.mMin.z);
  ret.max = glm::vec3(aabb.mMax.x, aabb.mMax.y, aabb.mMax.z);
  return ret;
}

WrapMode ModelLoader::convertTexWrapMode(const aiTextureMapMode &mode) {
  switch (mode) {
    case aiTextureMapMode_Wrap:
      return Wrap_REPEAT;
    case aiTextureMapMode_Clamp:
      return Wrap_CLAMP_TO_EDGE;
    case aiTextureMapMode_Mirror:
      return Wrap_MIRRORED_REPEAT;
    default:
      return Wrap_REPEAT;
  }
}

glm::mat4 ModelLoader::adjustModelCenter(const BoundingBox &bounds) {
  glm::mat4 modelTransform(1.0f);
  float boundsLen = glm::length(bounds.max - bounds.min);
  if (boundsLen < 1e-6f) {
    return modelTransform;
  }
  glm::vec3 trans = (bounds.max + bounds.min) / -2.f;
  trans.y = -bounds.min.y;
  modelTransform = glm::scale(modelTransform, glm::vec3(3.f / boundsLen));
  modelTransform = glm::translate(modelTransform, trans);
  return modelTransform;
}

void ModelLoader::preloadTextureFiles(const aiScene *scene, const std::string &resDir) {
  std::set<std::string> texPaths;
  for (unsigned int materialIdx = 0; materialIdx < scene->mNumMaterials; materialIdx++) {
    aiMaterial *material = scene->mMaterials[materialIdx];
    for (int texType = aiTextureType_NONE; texType <= AI_TEXTURE_TYPE_MAX; texType++) {
      auto textureType = static_cast<aiTextureType>(texType);
      unsigned int texCnt = material->GetTextureCount(textureType);
      for (unsigned int i = 0; i < texCnt; i++) {
        aiString textPath;
        aiReturn retStatus = material->GetTexture(textureType, i, &textPath);
        if (retStatus != aiReturn_SUCCESS || textPath.length == 0) {
          continue;
        }
        texPaths.insert(resDir + "/" + textPath.C_Str());
      }
    }
  }
  if (texPaths.empty()) {
    return;
  }

  size_t hwThreads = std::max<size_t>(1, static_cast<size_t>(std::thread::hardware_concurrency()));
  ThreadPool pool(std::min(texPaths.size(), hwThreads));
  for (const auto &path : texPaths) {
    // Capture path by value to avoid dangling reference across worker threads
    pool.pushTask([this, path](size_t) {
      loadTextureFile(path);
    });
  }
}

std::shared_ptr<Buffer<RGBA>> ModelLoader::loadTextureFile(const std::string &path) {
  {
    std::lock_guard<std::mutex> lock(texCacheMutex_);
    auto it = textureDataCache_.find(path);
    if (it != textureDataCache_.end()) {
      return it->second;
    }
  }

  LOGD("load texture, path: %s", path.c_str());

  auto buffer = ImageUtils::readImageRGBA(path);
  if (buffer == nullptr) {
    LOGD("load texture failed, path: %s", path.c_str());
    return nullptr;
  }

  {
    std::lock_guard<std::mutex> lock(texCacheMutex_);
    textureDataCache_[path] = buffer;
  }

  return buffer;
}

}  // namespace View
}  // namespace SoftGL
