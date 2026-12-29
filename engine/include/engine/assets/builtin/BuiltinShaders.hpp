#pragma once

#include "engine/assets/core/AssetHandle.hpp"
#include "engine/assets/core/ImportedAssetData.hpp"

#include <memory>
#include <span>
#include <string>
#include <string_view>

namespace engine::resources {
class ShaderAsset;
}

namespace engine::asset {

class IAssetManager;

namespace builtin {

inline constexpr std::string_view kSpriteShader = "shader_sprite";
inline constexpr std::string_view kLightShader = "shader_light";
inline constexpr std::string_view kCompositeShader = "shader_composite";
inline constexpr std::string_view kTextShader = "shader_text";
inline constexpr std::string_view kImGuiShader = "shader_imgui";

struct ShaderDef {
  std::string_view name;
  std::string_view key;
};

std::span<const ShaderDef> ShaderDefs();

AssetHandle HandleOf(std::string_view name);

std::string PathOf(std::string_view name);

std::shared_ptr<ImportedAssetData> CreateImportData(std::string_view name);

} // namespace builtin

} // namespace engine::asset
