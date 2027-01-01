/*
 * SoftGLRender
 * @author 	: keith@robot9.me
 *
 */

#pragma once

#include <set>
#include <string>
#include <unordered_map>
#include "Uniform.h"

namespace SoftGL {

class ShaderProgram {
 public:
  virtual ~ShaderProgram() = default;

  virtual int getId() const = 0;

  virtual void addDefine(const std::string &def) = 0;

  virtual void addDefines(const std::set<std::string> &defs) {
    for (const auto &str : defs) {
      addDefine(str);
    }
  }

  virtual void bindResources(const ShaderResources &resources) {
    for (const auto &kv : resources.blocks) {
      if (kv.second) {
        bindUniform(*kv.second);
      }
    }

    for (const auto &kv : resources.samplers) {
      if (kv.second) {
        bindUniform(*kv.second);
      }
    }
  }

 protected:
  virtual bool bindUniform(Uniform &uniform) {
    int hash = uniform.getHash();
    int location = -1;
    auto it = uniformLocations_.find(hash);
    if (it == uniformLocations_.end()) {
      location = uniform.getLocation(*this);
      uniformLocations_[hash] = location;
    } else {
      location = it->second;
    }

    if (location < 0) {
      return false;
    }

    uniform.bindProgram(*this, location);
    return true;
  }

 protected:
  std::unordered_map<int, int> uniformLocations_;
};

}
