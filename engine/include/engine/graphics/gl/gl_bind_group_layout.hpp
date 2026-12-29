#pragma once

#include "engine/graphics/BindGroupLayout.hpp"

namespace engine::graphics {

class BindGroupLayoutImpl final {
public:
  BindGroupLayoutImpl(Device &device,
                      const BindGroupLayoutCreateInfo &createInfo);
  ~BindGroupLayoutImpl() = default;

  BindGroupLayoutImpl(const BindGroupLayoutImpl &) = delete;
  BindGroupLayoutImpl &operator=(const BindGroupLayoutImpl &) = delete;

  [[nodiscard]] const BindGroupLayoutCreateInfo &Description() const noexcept {
    return m_createInfo;
  }

private:
  BindGroupLayoutCreateInfo m_createInfo;
};

} // namespace engine::graphics
