#pragma once

#include "engine/assets/core/Asset.hpp"
#include "engine/assets/core/AssetHandle.hpp"

#include <memory>

namespace engine::asset {
class FontImportResult;
}

namespace engine::resources {

class FontFinalizer {
public:
  static std::shared_ptr<asset::Asset>
  Finalize(asset::AssetHandle handle, const asset::FontImportResult &data);
};

} // namespace engine::resources
