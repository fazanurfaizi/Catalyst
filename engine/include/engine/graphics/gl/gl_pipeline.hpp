#pragma once

#include "engine/graphics/Pipeline.hpp"

#include "engine/graphics/ShaderStages.hpp"

#include "glad/gl.h"

#include <cstdint>

namespace engine::graphics {

class CommandList;

class PipelineImpl final {
public:
  PipelineImpl(Device &device, const PipelineCreateInfo &createInfo);
  ~PipelineImpl();

  PipelineImpl(const PipelineImpl &) = delete;
  PipelineImpl &operator=(const PipelineImpl &) = delete;

  void Apply(CommandList &commandList) const;

  [[nodiscard]] const PipelineCreateInfo &CreateInfo() const noexcept {
    return m_createInfo;
  }
  [[nodiscard]] std::uint32_t Program() const noexcept { return m_program; }
  [[nodiscard]] GLuint Vao() const noexcept { return m_vao; }
  [[nodiscard]] GLenum Topology() const noexcept { return m_topology; }

private:
  void ApplyFixedState() const;

  Device &m_device;
  PipelineCreateInfo m_createInfo;
  std::uint32_t m_program{0};
  GLuint m_vao{0};
  GLenum m_topology{GL_TRIANGLES};
};

} // namespace engine::graphics
