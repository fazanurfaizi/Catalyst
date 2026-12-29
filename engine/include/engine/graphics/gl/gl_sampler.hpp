#pragma once

#include "engine/graphics/Sampler.hpp"

#include "engine/graphics/gl/gl_objects.hpp"
#include "glad/gl.h"

namespace engine::graphics {

class SamplerImpl final {
public:
  SamplerImpl(Device &device, const SamplerCreateInfo &createInfo);
  ~SamplerImpl() = default;

  SamplerImpl(const SamplerImpl &) = delete;
  SamplerImpl &operator=(const SamplerImpl &) = delete;

  [[nodiscard]] GLuint GlName() const noexcept { return m_handle.GlName(); }

private:
  Device &m_device;
  GLSampler m_handle;
};

} // namespace engine::graphics
