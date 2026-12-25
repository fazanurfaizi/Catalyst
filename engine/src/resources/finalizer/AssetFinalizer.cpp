#include "engine/resources/finalizer/AssetFinalizer.hpp"

#include "engine/assets/core/Asset.hpp"
#include "engine/assets/core/AssetHandle.hpp"
#include "engine/assets/core/AssetType.hpp"
#include "engine/assets/core/ImportedAssetData.hpp"
#include "engine/assets/importer/animation/AnimationImportResult.hpp"
#include "engine/assets/importer/font/FontImportResult.hpp"
#include "engine/assets/importer/shader/ShaderImportResult.hpp"
#include "engine/assets/importer/sound/SoundImportResult.hpp"
#include "engine/assets/importer/texture-atlas/TextureAtlasImportResult.hpp"
#include "engine/assets/importer/texture2d/Texture2DImportResult.hpp"
#include "engine/resources/finalizer/AnimationFinalizer.hpp"
#include "engine/resources/finalizer/FontFinalizer.hpp"
#include "engine/resources/finalizer/ShaderFinalizer.hpp"
#include "engine/resources/finalizer/SoundFinalizer.hpp"
#include "engine/resources/finalizer/Texture2DFinalizer.hpp"
#include "engine/resources/finalizer/TextureAtlasFinalizer.hpp"
#include "engine/utils/Logger.hpp"

#include <memory>

namespace engine::resources {

std::shared_ptr<asset::Asset>
AssetFinalizer::Finalize(graphics::Device &device, asset::AssetHandle handle,
                         asset::ImportedAssetDataPtr data) {
  if (!data) {
    Logger::Error("[AssetFinalizer] null import data for handle %s",
                  handle.ToString().c_str());
    return nullptr;
  }

  switch (data->GetAssetType()) {
  case asset::AssetType::Texture2D:
    return Texture2DFinalizer::Finalize(
        device, handle,
        static_cast<const asset::Texture2DImportResult &>(*data));
  case asset::AssetType::TextureAtlas:
    return TextureAtlasFinalizer::Finalize(
        device, handle,
        static_cast<const asset::TextureAtlasImportResult &>(*data));
  case asset::AssetType::Font:
    return FontFinalizer::Finalize(
        device, handle, static_cast<const asset::FontImportResult &>(*data));
  case asset::AssetType::Sound:
    return SoundFinalizer::Finalize(
        device, handle, static_cast<const asset::SoundImportResult &>(*data));
  case asset::AssetType::Animation:
    return AnimationFinalizer::Finalize(
        device, handle,
        static_cast<const asset::AnimationImportResult &>(*data));
  case asset::AssetType::Shader:
    return ShaderFinalizer::Finalize(
        device, handle, static_cast<const asset::ShaderImportResult &>(*data));
  case asset::AssetType::Scene:
  case asset::AssetType::Prefab:
  case asset::AssetType::None:
  default:
    Logger::Error("[AssetFinalizer] no finalizer for type %s",
                  AssetTypeToString(data->GetAssetType()));
    return nullptr;
  }
}

} // namespace engine::resources
