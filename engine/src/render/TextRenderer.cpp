#include "engine/render/TextRenderer.hpp"

#include "engine/assets/importer/font/FontImportResult.hpp"
#include "engine/render/text/Font.hpp"
#include "engine/render/text/TextLayout.hpp"
#include "engine/resources/FontAsset.hpp"
#include "engine/resources/ShaderAsset.hpp"
#include "engine/utils/Logger.hpp"
#include "glad/gl.h"

#include <cstddef>
#include <glm/gtc/type_ptr.hpp>
#include <vector>

namespace engine::render {

namespace {

Glyph ConvertGlyph(const asset::GlyphCpu &src) {
  Glyph g;

  const glm::vec2 &tl = src.texCoords[0];
  const glm::vec2 &br = src.texCoords[2];

  g.uvMin = {tl.x, br.y};
  g.uvMax = {br.x, tl.y};

  g.size = glm::ivec2(src.size);
  g.advance = src.advance;
  g.bearing = glm::ivec2(src.positions[0]);

  return g;
}

} // namespace

TextRenderer::TextRenderer() {
  glGenVertexArrays(1, &m_vao);
  glGenBuffers(1, &m_vbo);
  glBindVertexArray(m_vao);
  glBindBuffer(GL_ARRAY_BUFFER, m_vbo);

  // Initial allocation
  glBufferData(GL_ARRAY_BUFFER, sizeof(Vertex) * 6, nullptr, GL_DYNAMIC_DRAW);

  glEnableVertexAttribArray(0);
  glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex),
                        reinterpret_cast<const void *>(offsetof(Vertex, position)));

  glEnableVertexAttribArray(1);
  glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex),
                        reinterpret_cast<const void *>(offsetof(Vertex, texCoords)));

  glBindBuffer(GL_ARRAY_BUFFER, 0);
  glBindVertexArray(0);
}

TextRenderer::~TextRenderer() {
  glDeleteVertexArrays(1, &m_vao);
  glDeleteBuffers(1, &m_vbo);
}

void TextRenderer::SetShader(resources::ShaderAsset *shader) {
  m_shaderOverride = nullptr;
  if (!shader || !shader->cpu) {
    return;
  }
  if (m_shader.Compile(shader->cpu->vertexSource, shader->cpu->fragmentSource)) {
    m_shaderOverride = &m_shader;
  }
}

// void TextRenderer::Draw(const Font &font, const std::string &text,
//                         const glm::vec2 &position, float scale,
//                         const glm::vec4 &color, const glm::mat4 &projection,
//                         float maxWidth, TextAlignment alignment) {
//
// }

Font *TextRenderer::GetOrUploadFont(const resources::FontAsset &fontAsset) {
  if (!fontAsset.cpu)
    return nullptr;

  const asset::AssetHandle handle = fontAsset.Handle();
  FontCacheEntry &entry = m_fontCache[handle];
  if (entry.cpu == fontAsset.cpu && entry.gpu)
    return entry.gpu.get();

  entry.gpu.reset();
  entry.cpu.reset();

  const asset::FontImportResult &cpu = *fontAsset.cpu;
  const std::size_t expected = static_cast<std::size_t>(cpu.atlasWidth) *
                               static_cast<std::size_t>(cpu.atlasHeight);
  if (cpu.atlasPixels.size() != expected) {
    Logger::Error("[TextRenderer] font atlas pixel buffer size mismatch: "
                  "have %zu, expected %zu",
                  cpu.atlasPixels.size(), expected);
    return nullptr;
  }

  auto font = std::make_unique<Font>();
  if (!font->UploadAtlasFromR8(cpu.atlasWidth, cpu.atlasHeight, cpu.atlasPixels.data())) {
    Logger::Error("[TextRenderer] font atlas upload failed");
    return nullptr;
  }

  for (std::size_t i = 0; i < cpu.glyphs.size(); ++i) {
    font->SetGlyph(cpu.firstCodepoint + static_cast<std::uint32_t>(i), ConvertGlyph(cpu.glyphs[i]));
  }
  font->SetMetrics(cpu.ascent, cpu.descent, cpu.lineGap);

  entry.cpu = fontAsset.cpu;
  entry.gpu = std::move(font);
  return entry.gpu.get();
}

void TextRenderer::Draw(const resources::FontAsset &font, const std::string &text,
                        const glm::vec2 &position, float scale, const glm::vec4 &color,
                        const glm::mat4 &projection, float maxWidth, TextAlignment alignment) {
  if (text.empty())
    return;

  const render::Font *gpu = GetOrUploadFont(font);
  if (!gpu) {
    Logger::Warn("[TextRenderer] font unavailable, skipping draw");
    return;
  }

  TextLayout::BuildTextBatch(*gpu, text, maxWidth, scale, alignment, m_vertices, position);

  if (m_vertices.empty())
    return;

  const GLboolean depthWasOn = glIsEnabled(GL_DEPTH_TEST);
  glDisable(GL_DEPTH_TEST);

  glEnable(GL_BLEND);
  glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

  Shader &shader = m_shaderOverride ? *m_shaderOverride : m_shader;

  shader.Bind();
  shader.SetMat4("uProjection", projection);
  shader.SetVec4("uTextColor", color);
  shader.SetInt("uText", 0);

  glActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D, gpu->GetTextureId());
  glBindVertexArray(m_vao);

  glBindBuffer(GL_ARRAY_BUFFER, m_vbo);
  glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(m_vertices.size() * sizeof(Vertex)),
               m_vertices.data(), GL_DYNAMIC_DRAW);
  glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(m_vertices.size()));

  if (depthWasOn)
    glEnable(GL_DEPTH_TEST);

  glBindBuffer(GL_ARRAY_BUFFER, 0);
  glBindVertexArray(0);
  glBindTexture(GL_TEXTURE_2D, 0);
  shader.Unbind();
}

} // namespace engine::render
