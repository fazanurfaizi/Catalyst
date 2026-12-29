#pragma once

#include "engine/assets/core/Asset.hpp"
#include "engine/assets/importer/shader/ShaderImportResult.hpp"

#include <memory>

namespace engine::resources {

class ShaderAsset : public asset::Asset {
public:
  explicit ShaderAsset(asset::AssetHandle handle) : asset::Asset(handle) {}

  asset::AssetType Type() const override { return StaticType(); }
  static asset::AssetType StaticType() { return asset::AssetType::Shader; }

  std::shared_ptr<const asset::ShaderImportResult> cpu;

  const char *DebugName() const noexcept {
    return cpu ? cpu->debugName.c_str() : "Unknown";
  }
};

} // namespace engine::resources
