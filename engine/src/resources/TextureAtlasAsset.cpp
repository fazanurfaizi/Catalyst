#include "engine/resources/TextureAtlasAsset.hpp"
#include "engine/utils/Logger.hpp"

namespace engine::resources {

bool TextureAtlasAsset::HandleGpuUpload() const {
  if (m_cpuPixels.empty()) {
    Logger::Error("[TextureAtlasAsset] no CPU pixel data to upload");
    return false;
  }

  const std::uint32_t maxSize = m_device.Info().maxTextureSize;
  if (m_spec.width > maxSize || m_spec.height > maxSize) {
    Logger::Error("[TextureAtlasAsset] atlas %ux%u exceeds max texture size %u",
                  m_spec.width, m_spec.height, maxSize);
    return false;
  }

  m_texture.Upload(m_device, static_cast<int>(m_spec.width),
                   static_cast<int>(m_spec.height), m_spec.format,
                   m_cpuPixels.data());
  return m_texture.IsValid();
}

} // namespace engine::resources
