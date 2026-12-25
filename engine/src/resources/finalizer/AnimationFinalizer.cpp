#include "engine/resources/finalizer/AnimationFinalizer.hpp"

#include "engine/animation/AnimationData.hpp"
#include "engine/assets/core/Asset.hpp"
#include "engine/assets/core/AssetHandle.hpp"
#include "engine/assets/importer/animation/AnimationImportResult.hpp"
#include "engine/graphics/Device.hpp"
#include "engine/resources/AnimationAsset.hpp"

#include <memory>
#include <utility>
#include <variant>

namespace engine::resources {

namespace {
animation::Keyframe MakeKeyframe(const asset::ParsedKeyframe &src) {
  animation::Keyframe dst;
  dst.time = src.time;
  dst.value = std::visit(
      [](auto &&v) -> animation::KeyframeValue {
        return animation::KeyframeValue{std::forward<decltype(v)>(v)};
      },
      src.value);
  return dst;
}
} // namespace

std::shared_ptr<asset::Asset>
AnimationFinalizer::Finalize([[maybe_unused]] graphics::Device &device,
                             asset::AssetHandle handle,
                             const asset::AnimationImportResult &data) {

  std::shared_ptr<resources::AnimationAsset> animation =
      std::make_shared<resources::AnimationAsset>(handle);
  animation->name = data.name;
  animation->duration = data.duration;
  animation->tracks.reserve(data.tracks.size());

  for (const asset::ParsedTrack &srcTrack : data.tracks) {
    animation::Track track;
    track.property = animation::TrackPropertyFromString(srcTrack.propertyName);
    track.keyframes.reserve(srcTrack.keyframes.size());
    for (const asset::ParsedKeyframe &srcKf : srcTrack.keyframes) {
      track.keyframes.emplace_back(MakeKeyframe(srcKf));
    }
    track.SortKeyframes();
    animation->tracks.emplace_back(std::move(track));
  }

  return std::static_pointer_cast<asset::Asset>(std::move(animation));
}

} // namespace engine::resources
