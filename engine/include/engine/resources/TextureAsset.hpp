#pragma once

#include "engine/assets/core/Asset.hpp"
#include "engine/graphics/Device.hpp"
#include "engine/render/texture/Texture.hpp"
#include "engine/resources/TextureFormat.hpp"

#include <cstdint>

namespace engine::resources {

class TextureAsset : public asset::Asset {
public:
  virtual ~TextureAsset() = default;

  virtual const TextureSpecification &GetSpecification() const {
    return m_spec;
  }

  virtual std::uint32_t GetWidth() const {
    return static_cast<std::uint32_t>(m_texture.Width());
  }
  virtual std::uint32_t GetHeight() const {
    return static_cast<std::uint32_t>(m_texture.Height());
  }

  bool EnsureGpu() const override;
  bool IsGpuReady() const override { return m_gpuReady; }
  void ReleaseGpu() const override;

  graphics::Texture *GetTexture() const {
    return m_gpuReady ? m_texture.GetTexture() : nullptr;
  }
  graphics::Sampler *GetSampler() const {
    return m_gpuReady ? m_texture.GetSampler() : nullptr;
  }

  void SetKeepCpuData(bool keep) noexcept { m_keepCpuData = keep; }
  bool KeepsCpuData() const noexcept { return m_keepCpuData; }
  bool HasCpuData() const noexcept { return !m_cpuPixels.empty(); }

  bool operator==(const TextureAsset &other) const {
    return m_texture.GetTexture() == other.m_texture.GetTexture();
  }
  bool equals(const TextureAsset &other) const { return *this == other; }

protected:
  TextureAsset(asset::AssetHandle handle, graphics::Device &device)
      : asset::Asset(handle), m_device(device) {}

  virtual bool HandleGpuUpload() const = 0;

  graphics::Device &m_device;
  TextureSpecification m_spec;

  mutable render::Texture m_texture;
  mutable bool m_gpuReady = false;
  mutable std::vector<std::uint8_t> m_cpuPixels;

  bool m_keepCpuData = false;
};

} // namespace engine::resources
