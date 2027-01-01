/*
 * SoftGLRender
 * @author 	: keith@robot9.me
 *
 */

#pragma once

#include <cstdint>
#include <glad/glad.h>
#include "Render/OpenGL/OpenGLUtils.h"
#include "Render/Vertex.h"

namespace SoftGL {

class VertexArrayObjectOpenGL : public VertexArrayObject {
 public:
  explicit VertexArrayObjectOpenGL(const VertexArray &vertexArr) {
    if (!vertexArr.vertexesBuffer || !vertexArr.indexBuffer) {
      return;
    }
    indicesCnt_ = vertexArr.indexBufferLength / sizeof(int32_t);
    vertexBufferLength_ = vertexArr.vertexesBufferLength;

    GL_CHECK(glGenVertexArrays(1, &vao_));
    GL_CHECK(glBindVertexArray(vao_));

    GL_CHECK(glGenBuffers(1, &vbo_));
    GL_CHECK(glBindBuffer(GL_ARRAY_BUFFER, vbo_));
    GL_CHECK(glBufferData(GL_ARRAY_BUFFER,
                          static_cast<GLsizeiptr>(vertexArr.vertexesBufferLength),
                          vertexArr.vertexesBuffer,
                          GL_STATIC_DRAW));

    for (size_t i = 0; i < vertexArr.vertexesDesc.size(); i++) {
      const auto &desc = vertexArr.vertexesDesc[i];
      GL_CHECK(glVertexAttribPointer(static_cast<GLuint>(i),
                                     static_cast<GLint>(desc.size),
                                     GL_FLOAT,
                                     GL_FALSE,
                                     static_cast<GLsizei>(desc.stride),
                                     reinterpret_cast<const void *>(desc.offset)));
      GL_CHECK(glEnableVertexAttribArray(static_cast<GLuint>(i)));
    }

    GL_CHECK(glGenBuffers(1, &ebo_));
    GL_CHECK(glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo_));
    GL_CHECK(glBufferData(GL_ELEMENT_ARRAY_BUFFER,
                          static_cast<GLsizeiptr>(vertexArr.indexBufferLength),
                          vertexArr.indexBuffer,
                          GL_STATIC_DRAW));

    GL_CHECK(glBindVertexArray(0));
  }

  ~VertexArrayObjectOpenGL() override {
    if (vbo_) {
      GL_CHECK(glDeleteBuffers(1, &vbo_));
    }
    if (ebo_) {
      GL_CHECK(glDeleteBuffers(1, &ebo_));
    }
    if (vao_) {
      GL_CHECK(glDeleteVertexArrays(1, &vao_));
    }
  }

  void updateVertexData(const void *data, size_t length) override {
    if (!vbo_ || !data || length == 0) {
      return;
    }
    GL_CHECK(glBindBuffer(GL_ARRAY_BUFFER, vbo_));
    if (length <= vertexBufferLength_) {
      GL_CHECK(glBufferSubData(GL_ARRAY_BUFFER, 0, static_cast<GLsizeiptr>(length), data));
    } else {
      vertexBufferLength_ = length;
      GL_CHECK(glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(length), data, GL_DYNAMIC_DRAW));
    }
  }

  int getId() const override {
    return static_cast<int>(vao_);
  }

  inline void bind() const {
    if (vao_) {
      GL_CHECK(glBindVertexArray(vao_));
    }
  }

  inline size_t getIndicesCnt() const {
    return indicesCnt_;
  }

 private:
  GLuint vao_ = 0;
  GLuint vbo_ = 0;
  GLuint ebo_ = 0;
  size_t vertexBufferLength_ = 0;
  size_t indicesCnt_ = 0;
};

}
