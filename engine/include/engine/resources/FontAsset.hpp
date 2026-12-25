#pragma once

#include "engine/assets/core/Asset.hpp"
#include "engine/assets/core/AssetHandle.hpp"
#include "engine/assets/core/AssetType.hpp"
#include "engine/assets/importer/font/FontImportResult.hpp"

#include <cstdint>
#include <memory>

namespace engine::resources {

class FontAsset : public asset::Asset {
public:
  explicit FontAsset(asset::AssetHandle handle) : asset::Asset(handle) {}

  static asset::AssetType StaticType() { return asset::AssetType::Font; }
  asset::AssetType Type() const override { return StaticType(); }

  std::shared_ptr<const asset::FontImportResult> cpu;

  std::uint32_t TextHeight() const noexcept { return cpu ? cpu->textHeight : 0; }

  bool HasCpuData() const noexcept { return cpu != nullptr; }
};

} // namespace engine::resources
