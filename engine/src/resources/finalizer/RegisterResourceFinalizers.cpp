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

void RegisterResourceFinalizers(asset::FinalizerRegistry &reg,
                                graphics::Device &device) {
  auto &dev = device;

  // CPU-only (tidak capture Device)
  reg.Register<asset::AnimationImportResult>(
      asset::AssetType::Animation,
      [&dev](asset::AssetHandle h, const asset::AnimationImportResult &d) {
        return resources::AnimationFinalizer::Finalize(dev, h, d);
      });
  reg.Register<asset::SoundImportResult>(
      asset::AssetType::Sound,
      [&dev](asset::AssetHandle h, const asset::SoundImportResult &d) {
        return resources::SoundFinalizer::Finalize(dev, h, d);
      });

  // GPU-aware (capture Device&)
  reg.Register<asset::Texture2DImportResult>(
      asset::AssetType::Texture2D,
      [&dev](asset::AssetHandle h, const asset::Texture2DImportResult &d) {
        return resources::Texture2DFinalizer::Finalize(dev, h, d);
      });
  reg.Register<asset::TextureAtlasImportResult>(
      asset::AssetType::TextureAtlas,
      [&dev](asset::AssetHandle h, const asset::TextureAtlasImportResult &d) {
        return resources::TextureAtlasFinalizer::Finalize(dev, h, d);
      });
  reg.Register<asset::ShaderImportResult>(
      asset::AssetType::Shader,
      [&dev](asset::AssetHandle h, const asset::ShaderImportResult &d) {
        return resources::ShaderFinalizer::Finalize(dev, h, d);
      });
  reg.Register<asset::FontImportResult>(
      asset::AssetType::Font,
      [&dev](asset::AssetHandle h, const asset::FontImportResult &d) {
        return resources::FontFinalizer::Finalize(dev, h, d);
      });
}

} // namespace engine::resources
