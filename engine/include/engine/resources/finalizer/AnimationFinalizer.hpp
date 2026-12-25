#pragma once

#include "engine/assets/core/Asset.hpp"
#include "engine/assets/core/AssetHandle.hpp"

#include <memory>

namespace engine::asset {
class AnimationImportResult;
}

namespace engine::graphics {
class Device;
}

namespace engine::resources {

class AnimationFinalizer {
public:
  static std::shared_ptr<asset::Asset>
  Finalize([[maybe_unused]] graphics::Device &device, asset::AssetHandle handle,
           const asset::AnimationImportResult &data);
};

} // namespace engine::resources
