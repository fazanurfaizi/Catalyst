#include "engine/render/sprite/SpriteDrawList.hpp"

#include <cstddef>

namespace engine::render {

void SpriteDrawList::Clear() {
  m_instances.clear();
  m_textures.clear();
  m_groups.clear();
}

void SpriteDrawList::Push(const glm::vec2 &pos, const glm::vec2 &scale, float rotation,
                          const math::Color &color, const Texture *texture, const glm::vec2 &uvMin,
                          const glm::vec2 &uvMax) {
  SpriteInstance instance{};
  instance.position = pos;
  instance.scale = scale;
  instance.rotation = rotation;
  instance.color = color.toVec4();
  instance.uvRect = {uvMin.x, uvMin.y, uvMax.x, uvMax.y};
  m_instances.push_back(instance);
  m_textures.push_back(texture);
}

void SpriteDrawList::BuildBatches() {
  m_groups.clear();
  if (m_instances.empty()) {
    return;
  }

  std::size_t start = 0;
  for (std::size_t i = 1; i <= m_instances.size(); ++i) {
    if (i == m_instances.size() || m_textures[i] != m_textures[start]) {
      m_groups.push_back({start, i - start, m_textures[start]});
      start = i;
    }
  }
}

} // namespace engine::render
