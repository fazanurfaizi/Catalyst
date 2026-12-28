#pragma once

#include "engine/math/Color.hpp"
#include "engine/render/sprite/SpriteDrawList.hpp"
#include "engine/render/text/Font.hpp"

#include "engine/render/text/TextAlignment.hpp"

#include <glm/glm.hpp>
#include <string>
#include <vector>

namespace engine::render {

struct LineInfo {
  std::string text;
  float width;
};

struct LayoutMetrics {
  std::vector<LineInfo> lines;
  float maxLineWidth = 0.0f;
  float lineHeight = 0.0f;
  float totalHeight = 0.0f;
};

class TextLayout {
public:
  static float MeasureStringWidth(const Font &font, const std::string &text, float scale);

  static std::vector<LineInfo> WrapText(const Font &font, const std::string &text, float maxWidth,
                                        float scale);

  static LayoutMetrics ComputeLayout(const Font &font, const std::string &text, float maxWidth,
                                     float scale);

  static void BuildTextBatch(const Font &font, const std::string &text, float maxWidth, float scale,
                             TextAlignment alignment, const math::Color &color,
                             std::vector<SpriteInstance> &outInstances,
                             const glm::vec2 &origin = glm::vec2(0.0f));
};

} // namespace engine::render
