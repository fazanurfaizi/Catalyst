#include "engine/resources/builtin/BuiltinShaderQueries.hpp"

#include "engine/assets/builtin/BuiltinShaders.hpp"

namespace engine::resources::builtin {

std::shared_ptr<ShaderAsset> AcquireShader(asset::IAssetManager &assets,
                                           std::string_view name) {
  if (auto shader = assets.AcquireByName<ShaderAsset>(name))
    return shader;
  return assets.Acquire<ShaderAsset>(asset::builtin::HandleOf(name));
}

} // namespace engine::resources::builtin
