/*
 * SoftGLRender
 * @author 	: keith@robot9.me
 *
 */

#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "Base/Geometry.h"
#include "Base/UUID.h"
#include "Render/PipelineStates.h"
#include "Render/Vertex.h"
#include "Material.h"

namespace SoftGL {
namespace View {

struct Vertex {
  glm::vec3 a_position;
  glm::vec2 a_texCoord;
  glm::vec3 a_normal;
  glm::vec3 a_tangent;
};

// Pure CPU mesh geometry + material reference (holds zero GPU handles and no cached raw pointers)
struct MeshData {
  int id = UUID<MeshData>().get();

  PrimitiveType primitiveType = Primitive_TRIANGLE;
  size_t primitiveCnt = 0;
  std::vector<Vertex> vertexes;
  std::vector<int32_t> indices;

  BoundingBox aabb{};
  std::shared_ptr<Material> material = nullptr;

  // Monotonic counter bumped when vertexes are mutated in-place (e.g. moving point light)
  uint64_t vertexVersion = 0;

  MeshData() = default;
  MeshData(const MeshData &rhs)
      : id(UUID<MeshData>().get()),
        primitiveType(rhs.primitiveType),
        primitiveCnt(rhs.primitiveCnt),
        vertexes(rhs.vertexes),
        indices(rhs.indices),
        aabb(rhs.aabb),
        material(rhs.material),
        vertexVersion(rhs.vertexVersion) {}
  MeshData(MeshData &&rhs) noexcept = default;

  MeshData &operator=(const MeshData &rhs) {
    if (this != &rhs) {
      id = UUID<MeshData>().get();
      primitiveType = rhs.primitiveType;
      primitiveCnt = rhs.primitiveCnt;
      vertexes = rhs.vertexes;
      indices = rhs.indices;
      aabb = rhs.aabb;
      material = rhs.material;
      vertexVersion = rhs.vertexVersion;
    }
    return *this;
  }
  MeshData &operator=(MeshData &&rhs) noexcept = default;

  void markVertexesDirty() {
    ++vertexVersion;
  }

  // Construct a transient VertexArray view on demand (never stores dangling pointers)
  VertexArray makeVertexArray() const {
    VertexArray va{};
    va.vertexSize = sizeof(Vertex);
    va.vertexesDesc = {
        {3, sizeof(Vertex), offsetof(Vertex, a_position)},
        {2, sizeof(Vertex), offsetof(Vertex, a_texCoord)},
        {3, sizeof(Vertex), offsetof(Vertex, a_normal)},
        {3, sizeof(Vertex), offsetof(Vertex, a_tangent)},
    };
    va.vertexesBuffer = vertexes.empty()
                            ? nullptr
                            : const_cast<uint8_t *>(reinterpret_cast<const uint8_t *>(vertexes.data()));
    va.vertexesBufferLength = vertexes.size() * sizeof(Vertex);
    va.indexBuffer = indices.empty() ? nullptr : const_cast<int32_t *>(indices.data());
    va.indexBufferLength = indices.size() * sizeof(int32_t);
    return va;
  }
};

struct ModelNode {
  glm::mat4 transform = glm::mat4(1.f);
  std::vector<MeshData> meshes;
  std::vector<ModelNode> children;
};

// Pure CPU 3D model asset (backend-agnostic)
struct Model {
  int id = UUID<Model>().get();
  std::string resourcePath;

  ModelNode rootNode;
  std::vector<std::shared_ptr<Material>> materials;
  BoundingBox rootAABB;

  size_t meshCnt = 0;
  size_t primitiveCnt = 0;
  size_t vertexCnt = 0;

  glm::mat4 centeredTransform = glm::mat4(1.f);
};

// Pure CPU scene container consumed read-only by any Viewer backend
struct DemoScene {
  std::shared_ptr<Model> model;
  MeshData worldAxis;
  MeshData pointLight;
  MeshData floor;
  MeshData skybox;
};

}  // namespace View
}  // namespace SoftGL
