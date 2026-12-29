#pragma once

#include "engine/assets/core/Asset.hpp"
#include "engine/resources/TextureFormat.hpp"

#include <cstdint>
#include <vector>

namespace engine::resources {

class TextureAsset : public asset::Asset {
public:
  virtual ~TextureAsset() = default;

  virtual const TextureSpecification &GetSpecification() const {
    return m_spec;
  }

  virtual std::uint32_t GetWidth() const noexcept { return m_spec.width; }
  virtual std::uint32_t GetHeight() const noexcept { return m_spec.height; }

  const std::vector<std::uint8_t> &CpuPixels() const noexcept {
    return m_cpuPixels;
  }
  bool HasCpuData() const noexcept { return !m_cpuPixels.empty(); }

  void SetKeepCpuData(bool keep) noexcept { m_keepCpuData = keep; }
  bool KeepsCpuData() const noexcept { return m_keepCpuData; }

  bool operator==(const TextureAsset &other) const {
    return Handle() == other.Handle();
  }
  bool equals(const TextureAsset &other) const { return *this == other; }

protected:
  explicit TextureAsset(asset::AssetHandle handle) : asset::Asset(handle) {}

  TextureSpecification m_spec;
  std::vector<std::uint8_t> m_cpuPixels;
  bool m_keepCpuData = false;
};

} // namespace engine::resources
