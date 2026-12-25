#pragma once

#include "engine/assets/core/Asset.hpp"
#include "engine/assets/core/AssetHandle.hpp"

#include <memory>

namespace engine::asset {
class ShaderImportResult;
}

namespace engine::resources {

class ShaderFinalizer {
public:
  static std::shared_ptr<asset::Asset>
  Finalize(asset::AssetHandle handle, const asset::ShaderImportResult &data);
};

} // namespace engine::resources
