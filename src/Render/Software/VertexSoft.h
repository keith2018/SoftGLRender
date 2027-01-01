/*
 * SoftGLRender
 * @author 	: keith@robot9.me
 *
 */

#pragma once

#include <cstdint>
#include <cstring>
#include "Base/UUID.h"
#include "Render/Vertex.h"

namespace SoftGL {

class VertexArrayObjectSoft : public VertexArrayObject {
 public:
  explicit VertexArrayObjectSoft(const VertexArray &vertexArray) {
    if (!vertexArray.vertexesBuffer || !vertexArray.indexBuffer || vertexArray.vertexesDesc.empty()) {
      return;
    }

    vertexStride = vertexArray.vertexesDesc[0].stride;
    if (vertexStride == 0) {
      return;
    }
    vertexCnt = vertexArray.vertexesBufferLength / vertexStride;
    vertexes.resize(vertexCnt * vertexStride);
    std::memcpy(vertexes.data(), vertexArray.vertexesBuffer, vertexes.size());

    indicesCnt = vertexArray.indexBufferLength / sizeof(int32_t);
    indices.resize(indicesCnt);
    std::memcpy(indices.data(), vertexArray.indexBuffer, indicesCnt * sizeof(int32_t));
  }

  void updateVertexData(const void *data, size_t length) override {
    if (!data || vertexes.empty()) {
      return;
    }
    std::memcpy(vertexes.data(), data, std::min(length, vertexes.size()));
  }

  int getId() const override {
    return uuid_.get();
  }

 public:
  size_t vertexStride = 0;
  size_t vertexCnt = 0;
  size_t indicesCnt = 0;
  std::vector<uint8_t> vertexes;
  std::vector<int32_t> indices;

 private:
  UUID<VertexArrayObjectSoft> uuid_;
};

}
