#pragma once

#include "engine/assets/core/Asset.hpp"
#include "engine/assets/core/AssetHandle.hpp"

#include <memory>

namespace engine::asset {
class TextureAtlasImportResult;
}

namespace engine::graphics {
class Device;
}

namespace engine::resources {

class TextureAtlasFinalizer {
public:
  static std::shared_ptr<asset::Asset>
  Finalize(graphics::Device &device, asset::AssetHandle handle,
           const asset::TextureAtlasImportResult &data);
};

} // namespace engine::resources
