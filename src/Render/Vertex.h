/*
 * SoftGLRender
 * @author 	: keith@robot9.me
 *
 */

#pragma once

#include <cstdint>
#include <memory>
#include <vector>
#include "Base/GLMInc.h"

namespace SoftGL {

class VertexArrayObject {
 public:
  virtual ~VertexArrayObject() = default;
  virtual int getId() const = 0;
  virtual void updateVertexData(const void *data, size_t length) = 0;
};

// Currently supports float attributes (1..4 components)
struct VertexAttributeDesc {
  size_t size = 0;
  size_t stride = 0;
  size_t offset = 0;

  VertexAttributeDesc() = default;
  VertexAttributeDesc(size_t sizeIn, size_t strideIn, size_t offsetIn)
      : size(sizeIn), stride(strideIn), offset(offsetIn) {}

  bool operator==(const VertexAttributeDesc &rhs) const {
    return size == rhs.size && stride == rhs.stride && offset == rhs.offset;
  }
};

struct VertexArray {
  size_t vertexSize = 0;
  std::vector<VertexAttributeDesc> vertexesDesc;

  uint8_t *vertexesBuffer = nullptr;
  size_t vertexesBufferLength = 0;

  int32_t *indexBuffer = nullptr;
  size_t indexBufferLength = 0;
};

}
