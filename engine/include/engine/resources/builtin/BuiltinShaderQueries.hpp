#pragma once

#include "engine/assets/manager/IAssetManager.hpp"
#include "engine/resources/ShaderAsset.hpp"

#include <memory>
#include <string_view>

namespace engine::resources::builtin {

std::shared_ptr<ShaderAsset> AcquireShader(asset::IAssetManager &assets,
                                           std::string_view name);

} // namespace engine::resources::builtin
