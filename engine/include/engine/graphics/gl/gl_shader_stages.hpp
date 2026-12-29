#pragma once

#include "engine/graphics/ShaderStages.hpp"

#include <cstdint>
#include <string>

namespace engine::graphics {

class ShaderStagesImpl final {
public:
  ShaderStagesImpl(Device &device, const ShaderStagesCreateInfo &createInfo);
  ~ShaderStagesImpl();

  ShaderStagesImpl(const ShaderStagesImpl &) = delete;
  ShaderStagesImpl &operator=(const ShaderStagesImpl &) = delete;

  [[nodiscard]] std::uint32_t Program() const noexcept { return m_program; }
  [[nodiscard]] const std::string &Name() const noexcept { return m_name; }

private:
  Device &m_device;
  std::string m_name;
  std::uint32_t m_program{0};
};

} // namespace engine::graphics
