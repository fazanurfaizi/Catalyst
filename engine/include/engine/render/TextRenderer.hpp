#pragma once

#include "engine/assets/core/AssetHandle.hpp"
#include "engine/render/gl/Shader.hpp"
#include "engine/render/text/TextLayout.hpp"
#include "engine/resources/FontAsset.hpp"

#include <glm/glm.hpp>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace engine::asset {
class FontImportResult;
}

namespace engine::resources {
class ShaderAsset;
}

namespace engine::render {

class Font;

class TextRenderer {
public:
  TextRenderer();
  ~TextRenderer();

  void Draw(const resources::FontAsset &font, const std::string &text, const glm::vec2 &position,
            float scale, const glm::vec4 &color, const glm::mat4 &projection, float maxWidth = 0.0f,
            TextAlignment alignment = TextAlignment::Left);

  void SetShader(resources::ShaderAsset *shader);

private:
  struct FontCacheEntry {
    std::shared_ptr<const asset::FontImportResult> cpu;
    std::unique_ptr<Font> gpu;
  };

  Font *GetOrUploadFont(const resources::FontAsset &font);

  GLuint m_vao = 0;
  GLuint m_vbo = 0;
  Shader m_shader;
  Shader *m_shaderOverride = nullptr;

  std::unordered_map<asset::AssetHandle, FontCacheEntry> m_fontCache;
  std::vector<Vertex> m_vertices;
};

} // namespace engine::render
