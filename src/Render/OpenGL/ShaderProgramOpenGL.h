/*
 * SoftGLRender
 * @author 	: keith@robot9.me
 *
 */

#pragma once

#include "Base/FileUtils.h"
#include "GLSLUtils.h"
#include "Render/ShaderProgram.h"

namespace SoftGL {

class ShaderProgramOpenGL : public ShaderProgram {
 public:
  ~ShaderProgramOpenGL() override = default;

  int getId() const override {
    return static_cast<int>(programId_);
  }

  void addDefine(const std::string &def) override {
    programGLSL_.addDefine(def);
  }

  bool compileAndLinkFile(const std::string &vsPath, const std::string &fsPath) {
    return compileAndLink(FileUtils::readText(vsPath), FileUtils::readText(fsPath));
  }

  bool compileAndLink(const std::string &vsSource, const std::string &fsSource) {
    bool ret = programGLSL_.loadSource(vsSource, fsSource);
    programId_ = programGLSL_.getId();
    return ret;
  }

  void bindResources(const ShaderResources &resources) override {
    uniformBlockBinding_ = 0;
    uniformSamplerBinding_ = 0;
    ShaderProgram::bindResources(resources);
  }

  inline void use() const {
    programGLSL_.use();
  }

  inline int nextUniformBlockBinding() {
    return uniformBlockBinding_++;
  }

  inline int nextUniformSamplerBinding() {
    return uniformSamplerBinding_++;
  }

 private:
  GLuint programId_ = 0;
  ProgramGLSL programGLSL_;

  int uniformBlockBinding_ = 0;
  int uniformSamplerBinding_ = 0;
};

}
