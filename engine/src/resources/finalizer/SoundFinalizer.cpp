#include "engine/resources/finalizer/SoundFinalizer.hpp"

#include "engine/assets/core/Asset.hpp"
#include "engine/assets/core/AssetHandle.hpp"
#include "engine/assets/importer/sound/SoundImportResult.hpp"
#include "engine/resources/SoundAsset.hpp"
#include "engine/utils/Logger.hpp"

#include <memory>

namespace engine::resources {

std::shared_ptr<asset::Asset>
SoundFinalizer::Finalize([[maybe_unused]] graphics::Device &device,
                         asset::AssetHandle handle,
                         const asset::SoundImportResult &data) {
  auto sound = std::make_shared<resources::SoundAsset>(handle);
  sound->sourcePath = data.absolutePath;
  sound->sampleRate = data.sampleRate;
  sound->channels = data.channels;

  if (data.sampleRate > 0 && data.frameCount > 0) {
    sound->durationSeconds =
        static_cast<float>(static_cast<double>(data.frameCount) /
                           static_cast<double>(data.sampleRate));
  }

  if (!sound) {
    Logger::Error("[SoundFinalizer] Audio::CreateSound failed for %s",
                  data.absolutePath.c_str());
    return nullptr;
  }
  return std::static_pointer_cast<asset::Asset>(std::move(sound));
}

} // namespace engine::resources
