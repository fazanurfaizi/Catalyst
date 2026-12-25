#include "engine/resources/finalizer/Texture2DFinalizer.hpp"

#include "engine/assets/core/Asset.hpp"
#include "engine/assets/core/AssetHandle.hpp"
#include "engine/assets/importer/texture2d/Texture2DImportResult.hpp"
#include "engine/resources/Texture2DAsset.hpp"
#include "engine/utils/Buffer.hpp"
#include "engine/utils/Logger.hpp"

#include <memory>

namespace engine::resources {

namespace {
resources::ImageFormat ToImageFormat(asset::TextureFormat format) {
  switch (format) {
  case asset::TextureFormat::RGB8:
    return resources::ImageFormat::RGB8;
  case asset::TextureFormat::RGBA8:
    return resources::ImageFormat::RGBA8;
  }
  return resources::ImageFormat::RGBA8;
}
} // namespace

std::shared_ptr<asset::Asset>
Texture2DFinalizer::Finalize(graphics::Device &device,
                             asset::AssetHandle handle,
                             const asset::Texture2DImportResult &data) {
  if (data.pixelBytes.empty() || data.width == 0 || data.height == 0) {
    Logger::Error("[Texture2DFinalizer] empty pixel data");
    return nullptr;
  }

  resources::TextureSpecification spec;
  spec.width = data.width;
  spec.height = data.height;
  spec.format = ToImageFormat(data.format);
  spec.magFilterLinear = data.magFilterLinear;

  Buffer buffer;
  buffer.data = const_cast<std::uint8_t *>(data.pixelBytes.data());
  buffer.size = data.pixelBytes.size();

  std::shared_ptr<asset::Asset> asset = resources::Texture2DAsset::Create(
      device, handle, spec, buffer, /*uploadImmediately=*/true);

  return std::static_pointer_cast<asset::Asset>(std::move(asset));
}

} // namespace engine::resources
