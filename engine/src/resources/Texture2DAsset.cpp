#include "engine/resources/Texture2DAsset.hpp"

#include "engine/utils/Logger.hpp"

namespace engine::resources {

std::shared_ptr<Texture2DAsset> Texture2DAsset::Create(asset::AssetHandle handle,
                                                       const TextureSpecification &spec,
                                                       const Buffer &data) {
  if (data.data == nullptr || data.size == 0) {
    Logger::Error("[Texture2DAsset] Create: empty buffer");
    return nullptr;
  }
  if (spec.width == 0 || spec.height == 0) {
    Logger::Error("[Texture2DAsset] Create: zero-sized texture");
    return nullptr;
  }

  auto asset = std::make_shared<Texture2DAsset>(handle);
  asset->m_spec = spec;
  asset->m_cpuPixels.assign(data.data, data.data + data.size);
  return asset;
}

void Texture2DAsset::SetData(Buffer data) {
  if (data.data == nullptr || data.size == 0) {
    Logger::Error("[Texture2DAsset] SetData: empty buffer");
    return;
  }
  m_cpuPixels.assign(data.data, data.data + data.size);
}

} // namespace engine::resources
