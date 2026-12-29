#include "engine/graphics/gl/gl_shader_stages.hpp"

#include "engine/graphics/gl/gl_shader.hpp"

#include "glad/gl.h"

namespace engine::graphics {

ShaderStagesImpl::ShaderStagesImpl(Device &device,
                                   const ShaderStagesCreateInfo &createInfo)
    : m_device(device), m_name(createInfo.name),
      m_program(CompileGlProgram(createInfo)) {}

ShaderStagesImpl::~ShaderStagesImpl() {
  if (m_program != 0) {
    glDeleteProgram(static_cast<GLuint>(m_program));
  }
}

} // namespace engine::graphics
