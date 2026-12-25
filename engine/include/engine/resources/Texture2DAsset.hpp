#pragma once

#include "engine/assets/core/AssetHandle.hpp"
#include "engine/assets/core/AssetType.hpp"
#include "engine/resources/TextureAsset.hpp"
#include "engine/utils/Buffer.hpp"

#include <memory>

namespace engine::resources {

class Texture2DAsset : public TextureAsset {
public:
  explicit Texture2DAsset(asset::AssetHandle handle) : TextureAsset(handle) {}

  static asset::AssetType StaticType() { return asset::AssetType::Texture2D; }
  asset::AssetType Type() const override { return StaticType(); }

  static std::shared_ptr<Texture2DAsset>
  Create(asset::AssetHandle handle, const TextureSpecification &spec,
         const Buffer &data);

  void SetData(Buffer data);
};

} // namespace engine::resources
