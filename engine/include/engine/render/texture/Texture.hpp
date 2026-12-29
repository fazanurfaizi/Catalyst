#pragma once

#include "engine/graphics/Sampler.hpp"
#include "engine/graphics/Texture.hpp"
#include "engine/resources/TextureFormat.hpp"

#include <cstdint>
#include <memory>

namespace engine::render {

class Texture {
public:
  Texture() = default;
  ~Texture();

  Texture(const Texture &) = delete;
  Texture &operator=(const Texture &) = delete;
  Texture(Texture &&) noexcept;
  Texture &operator=(Texture &&) noexcept;

  // Solid RGBA color
  void CreateSolid(graphics::Device &device, std::uint32_t rgba);

  void CreateCheckerboard(graphics::Device &device, int cells,
                          std::uint32_t colorA, std::uint32_t colorB);

  void Upload(graphics::Device &device, int width, int height,
              resources::ImageFormat format, const std::uint8_t *pixels,
              bool generateMipmaps = true);

  bool IsValid() const { return m_texture != nullptr; }

  graphics::Texture *GetTexture() const noexcept { return m_texture.get(); }
  graphics::Sampler *GetSampler() const noexcept { return m_sampler.get(); }

  int Width() const { return m_width; }
  int Height() const { return m_height; }

private:
  void Release();

  std::unique_ptr<graphics::Texture> m_texture;
  std::unique_ptr<graphics::Sampler> m_sampler;

  int m_width = 0;
  int m_height = 0;
};

} // namespace engine::render
