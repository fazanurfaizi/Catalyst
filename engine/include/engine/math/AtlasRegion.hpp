#pragma once

#include <glm/glm.hpp>

namespace engine::math {

struct AtlasRegion {
  glm::vec2 uvMin{0.0f, 0.0f};
  glm::vec2 uvMax{1.0f, 1.0f};
};

} // namespace engine::math
