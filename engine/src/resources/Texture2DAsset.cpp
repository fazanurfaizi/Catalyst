#include "engine/resources/Texture2DAsset.hpp"
#include "engine/utils/Logger.hpp"

namespace engine::resources {

Texture2DAsset::Texture2DAsset(asset::AssetHandle handle,
                               graphics::Device &device)
    : TextureAsset(handle, device) {}

std::shared_ptr<Texture2DAsset>
Texture2DAsset::Create(graphics::Device &device, asset::AssetHandle handle,
                       const TextureSpecification &spec, const Buffer &data,
                       bool uploadImmediately) {
  if (data.data == nullptr || data.size == 0) {
    Logger::Error("[Texture2DAsset] Create: empty buffer");
    return nullptr;
  }
  if (spec.width == 0 || spec.height == 0) {
    Logger::Error("[Texture2DAsset] Create: zero-sized texture");
    return nullptr;
  }

  auto asset = std::make_shared<Texture2DAsset>(handle, device);
  asset->m_spec = spec;
  asset->m_cpuPixels.assign(data.data, data.data + data.size);

  if (uploadImmediately && !asset->EnsureGpu()) {
    Logger::Error("[Texture2DAsset] eager upload failed for handle %s",
                  handle.ToString().c_str());
    return nullptr;
  }

  return asset;
}

bool Texture2DAsset::HandleGpuUpload() const {
  if (m_cpuPixels.empty()) {
    Logger::Error("[Texture2DAsset] no CPU pixel data to upload");
    return false;
  }

  m_texture.Upload(m_device, static_cast<int>(m_spec.width),
                   static_cast<int>(m_spec.height), m_spec.format,
                   m_cpuPixels.data());
  return m_texture.IsValid();
}

} // namespace engine::resources
