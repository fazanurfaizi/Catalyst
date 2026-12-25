#pragma once

#include "engine/assets/core/Asset.hpp"
#include "engine/assets/core/AssetHandle.hpp"

#include <memory>

namespace engine::asset {
class Texture2DImportResult;
}

namespace engine::graphics {
class Device;
}

namespace engine::resources {

class Texture2DFinalizer {
public:
  static std::shared_ptr<asset::Asset>
  Finalize(graphics::Device &device, asset::AssetHandle handle,
           const asset::Texture2DImportResult &data);
};

} // namespace engine::resources
