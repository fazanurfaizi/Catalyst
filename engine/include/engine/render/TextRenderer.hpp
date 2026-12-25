#pragma once

#include "engine/render/gl/Shader.hpp"
#include "engine/render/text/TextLayout.hpp"
#include "engine/resources/FontAsset.hpp"

#include <glm/glm.hpp>
#include <string>
#include <vector>

namespace engine::resources {
class ShaderAsset;
}

namespace engine::render {

class TextRenderer {
public:
  TextRenderer();
  ~TextRenderer();

  void Draw(const resources::FontAsset &font, const std::string &text, const glm::vec2 &position,
            float scale, const glm::vec4 &color, const glm::mat4 &projection, float maxWidth = 0.0f,
            TextAlignment alignment = TextAlignment::Left);

  void SetShader(resources::ShaderAsset *shader);

private:
  GLuint m_vao = 0;
  GLuint m_vbo = 0;
  Shader m_shader;
  Shader *m_shaderOverride = nullptr;

  std::vector<Vertex> m_vertices;
};

} // namespace engine::render
