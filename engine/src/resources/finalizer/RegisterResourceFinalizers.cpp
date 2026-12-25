#include "engine/resources/finalizer/RegisterResourceFinalizers.hpp"

#include "engine/assets/finalizer/FinalizerRegistry.hpp"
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

namespace engine::resources {

void RegisterResourceFinalizers(asset::FinalizerRegistry &reg) {
  reg.Register<asset::AnimationImportResult>(
      asset::AssetType::Animation,
      [](asset::AssetHandle h, const asset::AnimationImportResult &d) {
        return resources::AnimationFinalizer::Finalize(h, d);
      });
  reg.Register<asset::SoundImportResult>(
      asset::AssetType::Sound,
      [](asset::AssetHandle h, const asset::SoundImportResult &d) {
        return resources::SoundFinalizer::Finalize(h, d);
      });

  reg.Register<asset::Texture2DImportResult>(
      asset::AssetType::Texture2D,
      [](asset::AssetHandle h, const asset::Texture2DImportResult &d) {
        return resources::Texture2DFinalizer::Finalize(h, d);
      });
  reg.Register<asset::TextureAtlasImportResult>(
      asset::AssetType::TextureAtlas,
      [](asset::AssetHandle h, const asset::TextureAtlasImportResult &d) {
        return resources::TextureAtlasFinalizer::Finalize(h, d);
      });
  reg.Register<asset::ShaderImportResult>(
      asset::AssetType::Shader,
      [](asset::AssetHandle h, const asset::ShaderImportResult &d) {
        return resources::ShaderFinalizer::Finalize(h, d);
      });
  reg.Register<asset::FontImportResult>(
      asset::AssetType::Font,
      [](asset::AssetHandle h, const asset::FontImportResult &d) {
        return resources::FontFinalizer::Finalize(h, d);
      });
}

} // namespace engine::resources
