#include "engine/render/texture/Texture.hpp"

#include "engine/graphics/Device.hpp"
#include "engine/graphics/Enums.hpp"
#include "engine/graphics/Sampler.hpp"
#include "engine/resources/TextureFormat.hpp"

#include <glad/gl.h>

#include <vector>

namespace engine::render {

namespace {

struct GLFormat {
  GLint internalFormat;
  GLenum pixelFormat;
  std::uint32_t channels;
};

GLFormat ToGLFormat(resources::ImageFormat f) {
  switch (f) {
  case resources::ImageFormat::R8:
    return {GL_R8, GL_RED, 1};
  case resources::ImageFormat::RGB8:
    return {GL_RGB8, GL_RGB, 3};
  case resources::ImageFormat::RGBA8:
    return {GL_RGBA8, GL_RGBA, 4};
  case resources::ImageFormat::RGBA32F:
    return {GL_RGBA32F, GL_RGBA, 4};
  case resources::ImageFormat::None:
  default:
    return {GL_RGBA8, GL_RGBA, 4};
  }
}
} // namespace

Texture::~Texture() { Release(); }

Texture::Texture(Texture &&other) noexcept
    : m_texture(std::move(other.m_texture)),
      m_sampler(std::move(other.m_sampler)), m_width(other.m_width),
      m_height(other.m_height) {
  other.m_width = 0;
  other.m_height = 0;
}

Texture &Texture::operator=(Texture &&other) noexcept {
  if (this != &other) {
    Release();
    m_texture = std::move(other.m_texture);
    m_sampler = std::move(other.m_sampler);
    m_width = other.m_width;
    m_height = other.m_height;
    other.m_width = 0;
    other.m_height = 0;
  }
  return *this;
}

void Texture::Release() {
  m_sampler.reset();
  m_texture.reset();
  m_width = 0;
  m_height = 0;
}

void Texture::CreateSolid(graphics::Device &device, std::uint32_t rgba) {
  const std::uint8_t px[4] = {
      static_cast<std::uint8_t>((rgba >> 24) & 0xFF),
      static_cast<std::uint8_t>((rgba >> 16) & 0xFF),
      static_cast<std::uint8_t>((rgba >> 8) & 0xFF),
      static_cast<std::uint8_t>((rgba >> 0) & 0xFF),
  };
  Upload(device, 1, 1, resources::ImageFormat::RGBA8, px,
         /*generateMipmaps=*/false);
}

void Texture::CreateCheckerboard(graphics::Device &device, int cells,
                                 std::uint32_t colorA, std::uint32_t colorB) {
  if (cells < 1)
    cells = 1;

  constexpr int kCellPx = 8;
  const int size = cells * kCellPx;
  std::vector<std::uint8_t> pixels(static_cast<std::size_t>(size) * size * 4);

  auto unpack = [](std::uint32_t c, std::uint8_t out[4]) {
    out[0] = static_cast<std::uint8_t>((c >> 24) & 0xFF);
    out[1] = static_cast<std::uint8_t>((c >> 16) & 0xFF);
    out[2] = static_cast<std::uint8_t>((c >> 8) & 0xFF);
    out[3] = static_cast<std::uint8_t>((c >> 0) & 0xFF);
  };

  std::uint8_t a[4], b[4];
  unpack(colorA, a);
  unpack(colorB, b);

  for (int y = 0; y < size; ++y) {
    for (int x = 0; x < size; ++x) {
      const bool even = ((x / kCellPx) + (y / kCellPx)) % 2 == 0;
      const std::uint8_t *src = even ? a : b;
      const std::size_t idx = (static_cast<std::size_t>(y) * size + x) * 4;
      pixels[idx + 0] = src[0];
      pixels[idx + 1] = src[1];
      pixels[idx + 2] = src[2];
      pixels[idx + 3] = src[3];
    }
  }
  Upload(device, size, size, resources::ImageFormat::RGBA8, pixels.data(),
         /*generateMipmaps=*/true);
}

void Texture::Upload(graphics::Device &device, int width, int height,
                     resources::ImageFormat format, const std::uint8_t *pixels,
                     bool generateMipmaps) {
  if (width <= 0 || height <= 0 || !pixels)
    return;

  Release();

  const graphics::Format gpuFormat = resources::ToGraphicsFormat(format);
  if (gpuFormat == graphics::Format::Undefined) {
    return;
  }

  graphics::TextureCreateInfo info;
  info.format = gpuFormat;
  info.width = static_cast<std::uint32_t>(width);
  info.height = static_cast<std::uint32_t>(height);
  info.usage = graphics::TextureUsage::Sampled;
  info.mipmaps = generateMipmaps;
  info.debugName = "render::Texture";

  m_texture = device.CreateTexture(info);

  const std::uint32_t bytes = static_cast<std::uint32_t>(width) *
                              static_cast<std::uint32_t>(height) *
                              graphics::FormatByteSize(gpuFormat);

  m_texture->SetData(pixels, bytes, 0);
  if (generateMipmaps) {
    m_texture->GenerateMipmaps();
  }

  graphics::SamplerCreateInfo samplerInfo;
  samplerInfo.minFilter = graphics::Filter::Linear;
  samplerInfo.magFilter = graphics::Filter::Linear;
  samplerInfo.mipmapMode = graphics::Filter::Linear;
  samplerInfo.wrapU = graphics::AddressMode::ClampToEdge;
  samplerInfo.wrapV = graphics::AddressMode::ClampToEdge;
  samplerInfo.debugName = "render::Texture";

  m_sampler = device.CreateSampler(samplerInfo);
  m_width = width;
  m_height = height;
}

} // namespace engine::render
