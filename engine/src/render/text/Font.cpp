#include "engine/render/text/Font.hpp"

#include "engine/graphics/Device.hpp"
#include "engine/utils/Logger.hpp"

#include <limits>

namespace engine::render {

Font::Font() = default;

Font::~Font() = default;

bool Font::UploadAtlasFromR8(graphics::Device &device, std::uint32_t width, std::uint32_t height,
                             const std::uint8_t *coverage) {
  if (width == 0 || height == 0 || coverage == nullptr) {
    Logger::Error("[Font] UploadAtlasFromR8: empty atlas");
    return false;
  }

  if (width > static_cast<std::uint32_t>(std::numeric_limits<int>::max()) ||
      height > static_cast<std::uint32_t>(std::numeric_limits<int>::max())) {
    Logger::Error("[Render/Font] UploadAtlasFromR8: atlas dimensions %ux%u are too large", width,
                  height);
    return false;
  }

  m_atlas.Upload(device, static_cast<int>(width), static_cast<int>(height),
                 resources::ImageFormat::R8, coverage, /*generateMipmaps=*/false);
  if (!m_atlas.IsValid()) {
    Logger::Error("[Render/Font] UploadAtlasFromR8: atlas upload failed");
    return false;
  }
  return true;
}

void Font::SetGlyph(std::uint32_t codepoint, Glyph glyph) {
  m_glyphs[codepoint] = std::move(glyph);
}

const Glyph *Font::FindGlyph(std::uint32_t codepoint) const {
  auto it = m_glyphs.find(codepoint);
  return it != m_glyphs.end() ? &it->second : nullptr;
}

const Glyph &Font::GetCharacter(char c) const {
  return m_glyphs.at(static_cast<std::uint32_t>(static_cast<unsigned char>(c)));
}

} // namespace engine::render
