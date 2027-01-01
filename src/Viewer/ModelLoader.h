/*
 * SoftGLRender
 * @author 	: keith@robot9.me
 *
 */

#pragma once

#include <mutex>
#include <string>
#include <unordered_map>
#include <assimp/scene.h>

#include "Base/Buffer.h"
#include "Config.h"
#include "Model.h"

namespace SoftGL {
namespace View {

class ModelLoader {
 public:
  explicit ModelLoader(Config &config);

  bool loadModel(const std::string &filepath);
  bool loadSkybox(const std::string &filepath);

  inline DemoScene &getScene() { return scene_; }
  inline const DemoScene &getScene() const { return scene_; }

  inline size_t getModelPrimitiveCnt() const {
    if (scene_.model) {
      return scene_.model->primitiveCnt;
    }
    return 0;
  }

  static void loadCubeMesh(MeshData &mesh);

 private:
  void loadWorldAxis();
  void loadLights();
  void loadFloor();

  std::shared_ptr<Material> buildMaterial(const aiMaterial *ai_material, const std::string &resDir);
  bool processNode(const aiNode *ai_node, const aiScene *ai_scene, Model &outModel,
                   ModelNode &outNode, const glm::mat4 &parentTransform);
  bool processMesh(const aiMesh *ai_mesh, const Model &model, MeshData &outMesh);
  void processMaterialTextures(const aiMaterial *ai_material, aiTextureType textureType,
                               const std::string &resDir, Material &material);

  static glm::mat4 convertMatrix(const aiMatrix4x4 &m);
  static BoundingBox convertBoundingBox(const aiAABB &aabb);
  static WrapMode convertTexWrapMode(const aiTextureMapMode &mode);
  static glm::mat4 adjustModelCenter(const BoundingBox &bounds);

  void preloadTextureFiles(const aiScene *scene, const std::string &resDir);
  std::shared_ptr<Buffer<RGBA>> loadTextureFile(const std::string &path);

 private:
  Config &config_;

  DemoScene scene_;
  std::unordered_map<std::string, std::shared_ptr<Model>> modelCache_;
  std::unordered_map<std::string, std::shared_ptr<Buffer<RGBA>>> textureDataCache_;
  std::unordered_map<std::string, std::shared_ptr<Material>> skyboxMaterialCache_;

  std::mutex modelLoadMutex_;
  std::mutex texCacheMutex_;
};

}  // namespace View
}  // namespace SoftGL
