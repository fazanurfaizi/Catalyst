#pragma once

#include "engine/assets/core/Asset.hpp"
#include "engine/assets/core/AssetHandle.hpp"
#include "engine/assets/core/ImportedAssetData.hpp"

#include <memory>

namespace engine::resources {

class AssetFinalizer {
public:
  static std::shared_ptr<asset::Asset>
  Finalize(asset::AssetHandle handle, asset::ImportedAssetDataPtr data);
};

} // namespace engine::resources
