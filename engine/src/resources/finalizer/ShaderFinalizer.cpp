#include "engine/resources/finalizer/ShaderFinalizer.hpp"

#include "engine/assets/core/Asset.hpp"
#include "engine/assets/core/AssetHandle.hpp"
#include "engine/assets/importer/shader/ShaderImportResult.hpp"
#include "engine/resources/ShaderAsset.hpp"
#include "engine/utils/Logger.hpp"

namespace engine::resources {

std::shared_ptr<asset::Asset>
ShaderFinalizer::Finalize(graphics::Device &device, asset::AssetHandle handle,
                          const asset::ShaderImportResult &data) {
  if (data.vertexSource.empty() || data.fragmentSource.empty()) {
    Logger::Error("[ShaderFinalizer] '%s': empty source",
                  data.debugName.c_str());
    return nullptr;
  }

  auto asset = std::make_shared<resources::ShaderAsset>(handle, device);
  asset->cpu = std::make_shared<const asset::ShaderImportResult>(data);

  if (!asset->EnsureGpu()) {
    Logger::Error("[ShaderFinalizer] '%s': GPU compile failed",
                  data.debugName.c_str());
    return nullptr;
  }

  return std::static_pointer_cast<asset::Asset>(std::move(asset));
}

} // namespace engine::resources
