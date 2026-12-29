#pragma once

#include "engine/graphics/BindGroup.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace engine::graphics {

class CommandList;

class BindGroupImpl {
public:
  BindGroupImpl(Device &device, const BindGroupCreateInfo &createInfo);
  ~BindGroupImpl() = default;

  BindGroupImpl(const BindGroupImpl &) = delete;
  BindGroupImpl &operator=(const BindGroupImpl &) = delete;

  void Apply(CommandList &commandList,
             std::span<const std::uint32_t> dynamicOffsets) const;

private:
  struct Entry {
    std::uint32_t binding{0};
    BindingType type{BindingType::UniformBuffer};
    bool dynamicOffset{false};
    const Buffer *buffer{nullptr};
    std::size_t offset{0};
    std::size_t size{0};
    const Texture *texture{nullptr};
    const Sampler *sampler{nullptr};
  };

  std::vector<Entry> m_entries;
};

} // namespace engine::graphics
