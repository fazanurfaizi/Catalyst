#pragma once

#include "engine/assets/core/Asset.hpp"
#include "engine/assets/core/AssetHandle.hpp"

namespace engine::asset {
class ShaderImportResult;
}

namespace engine::graphics {
class Device;
}

namespace engine::resources {

class ShaderFinalizer {
public:
  static std::shared_ptr<asset::Asset>
  Finalize(graphics::Device &device, asset::AssetHandle handle,
           const asset::ShaderImportResult &data);
};

} // namespace engine::resources
