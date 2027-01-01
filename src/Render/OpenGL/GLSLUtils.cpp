/*
 * SoftGLRender
 * @author 	: keith@robot9.me
 *
 */

#include "GLSLUtils.h"
#include <sstream>
#include <vector>
#include "Base/FileUtils.h"
#include "Render/OpenGL/OpenGLUtils.h"

namespace SoftGL {

namespace {

std::string trimLeft(const std::string &s) {
  size_t i = 0;
  while (i < s.size() && (s[i] == ' ' || s[i] == '\t')) {
    i++;
  }
  return s.substr(i);
}

// Convert Vulkan-style GLSL 450 layout qualifiers on a single line into OpenGL 330 core compatible syntax:
//   - "layout (location = N) out ..."   -> "out ..."   (VS & FS)
//   - "layout (location = N) in ..."    -> "in ..."    (FS only; VS keeps attribute locations)
//   - "layout (binding = N, std140) uniform ..." -> "layout (std140) uniform ..."
//   - "layout (binding = N) uniform ..."         -> "uniform ..."
std::string preprocessLineForGL330(const std::string &line, bool isFragment) {
  std::string trimmed = trimLeft(line);
  if (trimmed.compare(0, 6, "layout") != 0) {
    return line;
  }

  size_t lparen = trimmed.find('(');
  size_t rparen = (lparen != std::string::npos) ? trimmed.find(')', lparen + 1) : std::string::npos;
  if (lparen == std::string::npos || rparen == std::string::npos) {
    return line;
  }

  std::string qualifiers = trimmed.substr(lparen + 1, rparen - lparen - 1);
  std::string rest = trimLeft(trimmed.substr(rparen + 1));

  if (rest.compare(0, 7, "uniform") == 0 && (rest.size() == 7 || rest[7] == ' ' || rest[7] == '\t')) {
    if (qualifiers.find("std140") != std::string::npos) {
      return "layout (std140) " + rest;
    }
    if (qualifiers.find("binding") != std::string::npos) {
      return rest;
    }
  } else if (rest.compare(0, 3, "out") == 0 && (rest.size() == 3 || rest[3] == ' ' || rest[3] == '\t')) {
    if (qualifiers.find("location") != std::string::npos) {
      return rest;
    }
  } else if (isFragment && rest.compare(0, 2, "in") == 0 && (rest.size() == 2 || rest[2] == ' ' || rest[2] == '\t')) {
    if (qualifiers.find("location") != std::string::npos) {
      return rest;
    }
  }

  return line;
}

std::string preprocessSourceForGL330(const std::string &source, bool isFragment) {
  std::istringstream iss(source);
  std::ostringstream oss;
  std::string line;
  while (std::getline(iss, line)) {
    if (!line.empty() && line.back() == '\r') {
      line.pop_back();
    }
    oss << preprocessLineForGL330(line, isFragment) << '\n';
  }
  return oss.str();
}

}  // namespace

void ShaderGLSL::setHeader(const std::string &header) {
  header_ = header;
}

void ShaderGLSL::addDefines(const std::string &def) {
  defines_ = def;
}

bool ShaderGLSL::loadSource(const std::string &source) {
  id_ = glCreateShader(type_);
  std::string shaderStr;
  if (type_ == GL_VERTEX_SHADER) {
    shaderStr = compatibleVertexPreprocess(header_ + defines_ + source);
  } else if (type_ == GL_FRAGMENT_SHADER) {
    shaderStr = compatibleFragmentPreprocess(header_ + defines_ + source);
  }
  if (shaderStr.empty()) {
    LOGE("ShaderGLSL::loadSource failed: empty source");
    destroy();
    return false;
  }

  const char *shaderStrPtr = shaderStr.c_str();
  auto length = static_cast<GLint>(shaderStr.length());
  GL_CHECK(glShaderSource(id_, 1, &shaderStrPtr, &length));
  GL_CHECK(glCompileShader(id_));

  GLint isCompiled = 0;
  GL_CHECK(glGetShaderiv(id_, GL_COMPILE_STATUS, &isCompiled));
  if (isCompiled == GL_FALSE) {
    GLint maxLength = 0;
    GL_CHECK(glGetShaderiv(id_, GL_INFO_LOG_LENGTH, &maxLength));
    std::vector<GLchar> infoLog(static_cast<size_t>(std::max(1, maxLength)));
    GL_CHECK(glGetShaderInfoLog(id_, maxLength, &maxLength, infoLog.data()));
    LOGE("compile shader failed: %s", infoLog.data());

    destroy();
    return false;
  }

  return true;
}

bool ShaderGLSL::loadFile(const std::string &path) {
  std::string source = FileUtils::readText(path);
  if (source.empty()) {
    LOGE("read shader source failed: %s", path.c_str());
    return false;
  }
  return loadSource(source);
}

void ShaderGLSL::destroy() {
  if (id_) {
    GL_CHECK(glDeleteShader(id_));
    id_ = 0;
  }
}

std::string ShaderGLSL::compatibleVertexPreprocess(const std::string &source) {
  return preprocessSourceForGL330(source, false);
}

std::string ShaderGLSL::compatibleFragmentPreprocess(const std::string &source) {
  return preprocessSourceForGL330(source, true);
}

void ProgramGLSL::addDefine(const std::string &def) {
  if (def.empty()) {
    return;
  }
  defines_ += ("#define " + def + " \n");
}

bool ProgramGLSL::loadShader(ShaderGLSL &vs, ShaderGLSL &fs) {
  id_ = glCreateProgram();
  GL_CHECK(glAttachShader(id_, vs.getId()));
  GL_CHECK(glAttachShader(id_, fs.getId()));
  GL_CHECK(glLinkProgram(id_));
  GL_CHECK(glValidateProgram(id_));

  GLint isLinked = 0;
  GL_CHECK(glGetProgramiv(id_, GL_LINK_STATUS, &isLinked));
  if (isLinked == GL_FALSE) {
    GLint maxLength = 0;
    GL_CHECK(glGetProgramiv(id_, GL_INFO_LOG_LENGTH, &maxLength));
    std::vector<GLchar> infoLog(static_cast<size_t>(std::max(1, maxLength)));
    GL_CHECK(glGetProgramInfoLog(id_, maxLength, &maxLength, infoLog.data()));
    LOGE("link program failed: %s", infoLog.data());

    destroy();
    return false;
  }

  return true;
}

bool ProgramGLSL::loadSource(const std::string &vsSource, const std::string &fsSource) {
  ShaderGLSL vs(GL_VERTEX_SHADER);
  ShaderGLSL fs(GL_FRAGMENT_SHADER);

  vs.addDefines(defines_);
  fs.addDefines(defines_);

  if (!vs.loadSource(vsSource)) {
    LOGE("load vertex shader source failed");
    return false;
  }
  if (!fs.loadSource(fsSource)) {
    LOGE("load fragment shader source failed");
    return false;
  }
  return loadShader(vs, fs);
}

bool ProgramGLSL::loadFile(const std::string &vsPath, const std::string &fsPath) {
  ShaderGLSL vs(GL_VERTEX_SHADER);
  ShaderGLSL fs(GL_FRAGMENT_SHADER);

  vs.addDefines(defines_);
  fs.addDefines(defines_);

  if (!vs.loadFile(vsPath)) {
    LOGE("load vertex shader file failed: %s", vsPath.c_str());
    return false;
  }
  if (!fs.loadFile(fsPath)) {
    LOGE("load fragment shader file failed: %s", fsPath.c_str());
    return false;
  }
  return loadShader(vs, fs);
}

void ProgramGLSL::use() const {
  if (id_) {
    GL_CHECK(glUseProgram(id_));
  } else {
    LOGE("failed to use program, not ready");
  }
}

void ProgramGLSL::destroy() {
  if (id_) {
    GL_CHECK(glDeleteProgram(id_));
    id_ = 0;
  }
}

}
