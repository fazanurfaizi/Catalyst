#include "engine/resources/finalizer/FontFinalizer.hpp"

#include "engine/assets/core/Asset.hpp"
#include "engine/assets/core/AssetHandle.hpp"
#include "engine/assets/importer/font/FontImportResult.hpp"
#include "engine/graphics/Device.hpp"
#include "engine/resources/FontAsset.hpp"
#include "engine/utils/Logger.hpp"
#include <memory>

namespace engine::resources {

std::shared_ptr<asset::Asset>
FontFinalizer::Finalize([[maybe_unused]] graphics::Device &device,
                        asset::AssetHandle handle,
                        const asset::FontImportResult &data) {
  const std::size_t expected = static_cast<std::size_t>(data.atlasWidth) *
                               static_cast<std::size_t>(data.atlasHeight);

  if (data.atlasPixels.size() != expected) {
    Logger::Error("[FontFinalizer] atlas pixel buffer size mismatch");
    return nullptr;
  }

  auto asset = std::make_shared<resources::FontAsset>(handle);
  asset->cpu = std::make_shared<const asset::FontImportResult>(data);

  if (!asset->EnsureGpu()) {
    Logger::Error("[FontFinalizer] GPU upload failed for handle %s",
                  handle.ToString().c_str());
    return nullptr;
  }

  return std::static_pointer_cast<asset::Asset>(std::move(asset));
}

} // namespace engine::resources
