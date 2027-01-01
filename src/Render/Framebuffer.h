/*
 * SoftGLRender
 * @author 	: keith@robot9.me
 *
 */

#pragma once

#include <cstdint>
#include <memory>
#include "Texture.h"

namespace SoftGL {

struct FrameBufferAttachment {
  std::shared_ptr<Texture> tex = nullptr;
  uint32_t layer = 0;  // cube map face index
  uint32_t level = 0;  // mipmap level
};

class FrameBuffer {
 public:
  explicit FrameBuffer(bool offscreen) : offscreen_(offscreen) {}
  virtual ~FrameBuffer() = default;

  virtual int getId() const = 0;
  virtual bool isValid() = 0;

  virtual void setColorAttachment(const std::shared_ptr<Texture> &color, int level) {
    colorAttachment_.tex = color;
    colorAttachment_.layer = 0;
    colorAttachment_.level = static_cast<uint32_t>(level);
    colorReady_ = (color != nullptr);
  }

  virtual void setColorAttachment(const std::shared_ptr<Texture> &color, CubeMapFace face, int level) {
    colorAttachment_.tex = color;
    colorAttachment_.layer = static_cast<uint32_t>(face);
    colorAttachment_.level = static_cast<uint32_t>(level);
    colorReady_ = (color != nullptr);
  }

  virtual void setDepthAttachment(const std::shared_ptr<Texture> &depth) {
    depthAttachment_.tex = depth;
    depthAttachment_.layer = 0;
    depthAttachment_.level = 0;
    depthReady_ = (depth != nullptr);
  }

  inline const FrameBufferAttachment &getColorAttachment() const {
    return colorAttachment_;
  }

  inline const FrameBufferAttachment &getDepthAttachment() const {
    return depthAttachment_;
  }

  inline bool isColorReady() const {
    return colorReady_;
  }

  inline bool isDepthReady() const {
    return depthReady_;
  }

  inline bool isMultiSample() const {
    if (colorReady_) {
      return colorAttachment_.tex->multiSample;
    }
    if (depthReady_) {
      return depthAttachment_.tex->multiSample;
    }
    return false;
  }

  inline bool isOffscreen() const {
    return offscreen_;
  }

  inline void setOffscreen(bool offscreen) {
    offscreen_ = offscreen;
  }

 protected:
  bool offscreen_ = false;
  bool colorReady_ = false;
  bool depthReady_ = false;

  FrameBufferAttachment colorAttachment_{};
  FrameBufferAttachment depthAttachment_{};
};

}
