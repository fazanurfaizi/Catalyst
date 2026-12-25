#include "engine/resources/finalizer/TextureAtlasFinalizer.hpp"

#include "engine/assets/core/Asset.hpp"
#include "engine/assets/core/AssetHandle.hpp"
#include "engine/assets/importer/texture-atlas/TextureAtlasImportResult.hpp"
#include "engine/resources/TextureAtlasAsset.hpp"
#include "engine/resources/TextureFormat.hpp"
#include "engine/utils/Logger.hpp"

#include <memory>

namespace engine::resources {

std::shared_ptr<asset::Asset>
TextureAtlasFinalizer::Finalize(graphics::Device &device,
                                asset::AssetHandle handle,
                                const asset::TextureAtlasImportResult &data) {
  if (data.rgba8.empty() || data.width == 0 || data.height == 0) {
    Logger::Error("[TextureAtlasFinalizer] empty atlas");
    return nullptr;
  }

  resources::TextureSpecification spec;
  spec.width = static_cast<std::uint32_t>(data.width);
  spec.height = static_cast<std::uint32_t>(data.height);
  spec.format = resources::ImageFormat::RGBA8;
  spec.magFilterLinear = false;

  auto asset = std::make_shared<resources::TextureAtlasAsset>(handle, device);
  asset->AssignCpuPixels(spec, data.rgba8);

  for (const auto &[name, region] : data.regions) {
    asset->AssignRegion(name, region);
  }

  if (!asset->EnsureGpu()) {
    Logger::Error("[TextureAtlasFinalizer] GPU upload failed");
    return nullptr;
  }

  return std::static_pointer_cast<asset::Asset>(std::move(asset));
}

} // namespace engine::resources
