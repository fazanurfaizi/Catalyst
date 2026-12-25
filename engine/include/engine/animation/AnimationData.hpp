#pragma once

#include <glm/glm.hpp>

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace engine::animation {

enum class EaseType : std::uint8_t {
  None = 0,
};

// clang-format off
enum class TrackProperty : std::uint16_t {
  None = 0,
  // Transform
  Position, PositionX, PositionY, PositionZ,
  Rotation, Scale, ScaleX, ScaleY,
  // Sprite
  Color, ColorR, ColorG, ColorB, ColorA,
  // Camera
  CameraSize,
};
// clang-format on

extern const std::map<std::string, TrackProperty, std::less<>>
    StringToTrackProperty;

using KeyframeValue = std::variant<float, int, bool, std::string, glm::vec2,
                                   glm::vec3, glm::vec4>;

struct Keyframe {
  float time = 0.0f;
  KeyframeValue value = 0.0f;

  void InitializeZero(TrackProperty property);
};

struct Track {
  TrackProperty property = TrackProperty::None; // ← default-init
  std::vector<Keyframe> keyframes;

  void SortKeyframes();
};

[[nodiscard]] const char *TrackPropertyToString(TrackProperty tp) noexcept;
[[nodiscard]] TrackProperty
TrackPropertyFromString(std::string_view str) noexcept;

[[nodiscard]] float Ease(float t,
                         EaseType easeFunction = EaseType::None) noexcept;
[[nodiscard]] KeyframeValue Lerp(KeyframeValue a, KeyframeValue b, float t);

} // namespace engine::animation
