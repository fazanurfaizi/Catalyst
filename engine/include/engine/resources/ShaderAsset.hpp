#pragma once

#include "engine/assets/core/Asset.hpp"
#include "engine/assets/importer/shader/ShaderImportResult.hpp"
#include "engine/graphics/ShaderStages.hpp"

#include <memory>

namespace engine::resources {

class ShaderAsset : public asset::Asset {
public:
  ShaderAsset(asset::AssetHandle handle, graphics::Device &device)
      : asset::Asset(handle), m_device(device) {}

  asset::AssetType Type() const override { return StaticType(); }
  static asset::AssetType StaticType() { return asset::AssetType::Shader; }

  std::shared_ptr<const asset::ShaderImportResult> cpu;

  bool EnsureGpu() const override;
  bool IsGpuReady() const override { return m_stages != nullptr; }
  void ReleaseGpu() const override;

  graphics::ShaderStages *Stages() const noexcept {
    return m_stages ? m_stages.get() : nullptr;
  }

  const char *DebugName() const noexcept {
    return cpu ? cpu->debugName.c_str() : "Unknown";
  }

private:
  graphics::Device &m_device;
  mutable std::unique_ptr<graphics::ShaderStages> m_stages;
};

} // namespace engine::resources
