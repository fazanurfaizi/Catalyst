#include "engine/graphics/gl/gl_sampler.hpp"

#include "engine/utils/Logger.hpp"

#include "glad/gl.h"

#include <cstdlib>

namespace engine::graphics {

namespace {

[[nodiscard]] GLenum ToGlMinFilter(const Filter minFilter,
                                   const Filter mimapMode) {
  if (mimapMode == Filter::Nearest) {
    return minFilter == Filter::Nearest ? GL_NEAREST_MIPMAP_NEAREST
                                        : GL_LINEAR_MIPMAP_NEAREST;
  }
  return minFilter == Filter::Nearest ? GL_NEAREST_MIPMAP_LINEAR
                                      : GL_LINEAR_MIPMAP_LINEAR;
}

[[nodiscard]] GLenum ToGlMagFilter(const Filter filter) {
  return filter == Filter::Nearest ? GL_NEAREST : GL_LINEAR;
}

[[nodiscard]] GLenum ToGlWrap(const AddressMode mode) {
  switch (mode) {
  case AddressMode::Repeat:
    return GL_REPEAT;
  case AddressMode::MirroredRepeat:
    return GL_MIRRORED_REPEAT;
  case AddressMode::ClampToEdge:
    return GL_CLAMP_TO_EDGE;
  }
  return GL_CLAMP_TO_EDGE;
}

[[nodiscard]] GLuint CreateGlSampler() {
  GLuint name{0};
  glCreateSamplers(1, &name);
  if (name == 0) {
    Logger::Error("[gl/Sampler] glCreateSamplers failed");
    std::abort();
  }
  return name;
}

} // namespace

SamplerImpl::SamplerImpl(Device &device, const SamplerCreateInfo &createInfo)
    : m_device(device), m_handle(CreateGlSampler()) {
  const GLuint name = m_handle.GlName();

  glSamplerParameteri(name, GL_TEXTURE_MIN_FILTER,
                      static_cast<GLint>(ToGlMinFilter(createInfo.minFilter,
                                                       createInfo.mipmapMode)));
  glSamplerParameteri(name, GL_TEXTURE_MAG_FILTER,
                      static_cast<GLint>(ToGlMagFilter(createInfo.magFilter)));
  glSamplerParameteri(name, GL_TEXTURE_WRAP_S,
                      static_cast<GLint>(ToGlWrap(createInfo.wrapU)));
  glSamplerParameteri(name, GL_TEXTURE_WRAP_T,
                      static_cast<GLint>(ToGlWrap(createInfo.wrapV)));

  if (createInfo.maxAnisotropy > 1.0f) {
    glSamplerParameterf(name, GL_TEXTURE_MAX_ANISOTROPY,
                        createInfo.maxAnisotropy);
  }
}

} // namespace engine::graphics
