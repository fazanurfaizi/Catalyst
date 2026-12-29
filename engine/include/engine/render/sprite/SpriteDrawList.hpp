#pragma once

#include "engine/math/Color.hpp"
#include "engine/render/texture/Texture.hpp"
#include <glm/glm.hpp>
#include <vector>

namespace engine::render {

struct SpriteInstance {
  glm::vec2 position;
  glm::vec2 scale;
  float rotation;
  float _pad[3];
  glm::vec4 color;
  glm::vec4 uvRect;
};

static_assert(sizeof(SpriteInstance) == 64, "SpriteInstance must be 64");

class SpriteDrawList {
public:
  struct Group {
    std::size_t start;
    std::size_t count;
    const Texture *texture;
  };

  void Clear();
  void Push(const glm::vec2 &pos, const glm::vec2 &scale, float rotation, const math::Color &color,
            const Texture *texture, const glm::vec2 &uvMin, const glm::vec2 &uvMax);
  void BuildBatches();

  std::size_t Size() const { return m_instances.size(); }
  const std::vector<Group> &Groups() const { return m_groups; }
  const std::vector<SpriteInstance> &Instances() const { return m_instances; }

private:
  std::vector<SpriteInstance> m_instances;
  std::vector<const Texture *> m_textures;
  std::vector<Group> m_groups;
};

} // namespace engine::render
