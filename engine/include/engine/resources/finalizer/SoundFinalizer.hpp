#pragma once

#include "engine/assets/core/Asset.hpp"
#include "engine/assets/core/AssetHandle.hpp"

#include <memory>

namespace engine::asset {
class SoundImportResult;
}

namespace engine::resources {

class SoundFinalizer {
public:
  static std::shared_ptr<asset::Asset>
  Finalize(asset::AssetHandle handle, const asset::SoundImportResult &data);
};

} // namespace engine::resources
