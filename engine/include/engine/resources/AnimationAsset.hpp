#pragma once

#include "engine/animation/AnimationData.hpp"
#include "engine/assets/core/Asset.hpp"
#include "engine/assets/core/AssetHandle.hpp"
#include "engine/assets/core/AssetType.hpp"

#include <glm/glm.hpp>

#include <string>

namespace engine::resources {

class AnimationAsset : public asset::Asset {
public:
  explicit AnimationAsset(asset::AssetHandle handle) : asset::Asset(handle) {}

  static asset::AssetType StaticType() { return asset::AssetType::Animation; }
  asset::AssetType Type() const override { return StaticType(); }

public:
  std::vector<animation::Track> tracks = {};
  std::string name;
  float duration = 0.0f;
  bool loop = false;
};

} // namespace engine::resources
