#pragma once

#include "glad/gl.h"
#include <utility>

namespace engine::graphics {

class DeviceImpl;

// RAII owner for a single OpenGL buffer name. Header-only on purpose: it has no
// dependencies beyond the name and is used by several backend files.
class GLBuffer final {
public:
  GLBuffer() = default;

  explicit GLBuffer(GLuint name, DeviceImpl *deviceImpl = nullptr) noexcept
      : m_deviceImpl{deviceImpl}, m_glName{name} {}

  ~GLBuffer() noexcept { Reset(); }

  GLBuffer(const GLBuffer &) = delete;
  GLBuffer &operator=(const GLBuffer &) = delete;

  GLBuffer(GLBuffer &&other) noexcept
      : m_deviceImpl{other.m_deviceImpl}, m_glName{other.m_glName} {
    other.m_glName = 0;
  }

  GLBuffer &operator=(GLBuffer &&other) noexcept {
    if (this != &other) {
      Reset();
      m_deviceImpl = other.m_deviceImpl;
      m_glName = other.m_glName;
      other.m_glName = 0;
    }
    return *this;
  }

  [[nodiscard]] GLuint GlName() const noexcept { return m_glName; }

private:
  void Reset() noexcept {
    if (m_glName != 0) {
      glDeleteBuffers(1, &m_glName);
      m_glName = 0;
    }
  }

  DeviceImpl *m_deviceImpl{nullptr};
  GLuint m_glName{0};
};

class GLTexture final {
public:
  explicit GLTexture(GLuint name, bool owned = true,
                     DeviceImpl *deviceImpl = nullptr) noexcept
      : m_deviceImpl(deviceImpl), m_glName(name), m_owned(owned) {}

  ~GLTexture() noexcept { Reset(); }

  GLTexture(const GLTexture &) = delete;
  void operator=(const GLTexture &) = delete;

  GLTexture(GLTexture &&other) noexcept
      : m_deviceImpl(std::exchange(other.m_deviceImpl, nullptr)),
        m_glName(std::exchange(other.m_glName, 0)),
        m_owned(std::exchange(other.m_owned, false)) {}

  GLTexture &operator=(GLTexture &&other) noexcept {
    if (this != &other) {
      Reset();
      m_deviceImpl = other.m_deviceImpl;
      m_glName = other.m_glName;
      m_owned = other.m_owned;
      other.m_glName = 0;
      other.m_owned = false;
    }
    return *this;
  }

  [[nodiscard]] GLuint GlName() const noexcept { return m_glName; }

private:
  void Reset() {
    if (m_owned && (m_glName != 0)) {
      glDeleteTextures(1, &m_glName);
    }
  }

  DeviceImpl *m_deviceImpl{nullptr};
  GLuint m_glName{0};
  bool m_owned{true};
};

class GLSampler {
public:
  GLSampler() = default;
  explicit GLSampler(GLuint name, bool owned = false) noexcept
      : m_glName(name), m_owned(owned) {}
  ~GLSampler() noexcept { Reset(); }

  GLSampler(const GLSampler &) = delete;
  GLSampler &operator=(const GLSampler &) = delete;

  GLSampler(GLSampler &&other) noexcept
      : m_glName(other.m_glName), m_owned(other.m_owned) {
    other.m_glName = 0;
    other.m_owned = false;
  }
  GLSampler &operator=(GLSampler &&other) noexcept {
    if (this != &other) {
      Reset();
      m_glName = other.m_glName;
      m_owned = other.m_owned;
      other.m_glName = 0;
      other.m_owned = false;
    }
    return *this;
  }

  [[nodiscard]] GLuint GlName() const noexcept { return m_glName; }

private:
  void Reset() noexcept {
    if (m_owned && m_glName != 0) {
      glDeleteSamplers(1, &m_glName);
    }
    m_glName = 0;
    m_owned = false;
  }

  GLuint m_glName{0};
  bool m_owned{false};
};

class GLFramebuffer {
public:
  GLFramebuffer() = default;
  explicit GLFramebuffer(GLuint name, bool owned = false) noexcept
      : m_glName(name), m_owned(owned) {}
  ~GLFramebuffer() noexcept { Reset(); }

  GLFramebuffer(const GLFramebuffer &) = delete;
  GLFramebuffer &operator=(const GLFramebuffer &) = delete;

  GLFramebuffer(GLFramebuffer &&other) noexcept
      : m_glName(other.m_glName), m_owned(other.m_owned) {
    other.m_glName = 0;
    other.m_owned = false;
  }
  GLFramebuffer &operator=(GLFramebuffer &&other) noexcept {
    if (this != &other) {
      Reset();
      m_glName = other.m_glName;
      m_owned = other.m_owned;
      other.m_glName = 0;
      other.m_owned = false;
    }
    return *this;
  }

  [[nodiscard]] GLuint GlName() const noexcept { return m_glName; }

private:
  void Reset() noexcept {
    if (m_owned && m_glName != 0) {
      glDeleteFramebuffers(1, &m_glName);
    }
    m_glName = 0;
    m_owned = false;
  }

  GLuint m_glName{0};
  bool m_owned{false};
};

class GLRenderbuffer {
public:
  GLRenderbuffer() = default;
  explicit GLRenderbuffer(GLuint name, bool owned = false) noexcept
      : m_glName(name), m_owned(owned) {}
  ~GLRenderbuffer() noexcept { Reset(); }

  GLRenderbuffer(const GLRenderbuffer &) = delete;
  GLRenderbuffer &operator=(const GLRenderbuffer &) = delete;

  GLRenderbuffer(GLRenderbuffer &&other) noexcept
      : m_glName(other.m_glName), m_owned(other.m_owned) {
    other.m_glName = 0;
    other.m_owned = false;
  }
  GLRenderbuffer &operator=(GLRenderbuffer &&other) noexcept {
    if (this != &other) {
      Reset();
      m_glName = other.m_glName;
      m_owned = other.m_owned;
      other.m_glName = 0;
      other.m_owned = false;
    }
    return *this;
  }

  [[nodiscard]] GLuint GlName() const noexcept { return m_glName; }

private:
  void Reset() noexcept {
    if (m_owned && m_glName != 0) {
      glDeleteRenderbuffers(1, &m_glName);
    }
    m_glName = 0;
    m_owned = false;
  }

  GLuint m_glName{0};
  bool m_owned{false};
};
} // namespace engine::graphics
