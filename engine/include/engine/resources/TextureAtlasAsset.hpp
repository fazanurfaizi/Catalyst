#pragma once

#include "engine/math/AtlasRegion.hpp"
#include "engine/render/texture/Texture.hpp"
#include "engine/resources/TextureAsset.hpp"
#include "engine/resources/TextureFormat.hpp"
#include "engine/utils/StringHash.hpp"

#include <glm/glm.hpp>

#include <string>
#include <unordered_map>
#include <utility>

namespace engine::resources {

class TextureAtlasAsset : public TextureAsset {
public:
  using RegionId = std::uint16_t;
  static constexpr RegionId kInvalidRegionId =
      std::numeric_limits<RegionId>::max();

  explicit TextureAtlasAsset(asset::AssetHandle handle,
                             graphics::Device &device)
      : TextureAsset(handle, device) {}

  static asset::AssetType StaticType() {
    return asset::AssetType::TextureAtlas;
  }
  asset::AssetType Type() const override { return StaticType(); }

  const math::AtlasRegion *GetRegion(const std::string &name) const {
    auto it = m_nameToId.find(name);
    return it == m_nameToId.end() ? nullptr : &m_regionsById[it->second];
  }

  RegionId GetRegionId(std::string_view name) const {
    auto it = m_nameToId.find(name);
    return it == m_nameToId.end() ? kInvalidRegionId : it->second;
  }

  const math::AtlasRegion *GetRegionById(RegionId id) const {
    return IsValid(id) ? &m_regionsById[id] : nullptr;
  }

  std::string_view GetRegionNameById(RegionId id) const {
    return IsValid(id) ? std::string_view(m_regionNamesById[id])
                       : std::string_view{};
  }

  bool IsValid(RegionId id) const { return id < m_regionsById.size(); }

  std::size_t RegionCount() const { return m_regionsById.size(); }

  const render::Texture &GetTexture() const noexcept { return m_texture; }

  void AssignRegion(std::string name, math::AtlasRegion region) {
    const RegionId id = static_cast<RegionId>(m_regionsById.size());
    m_regionsById.push_back(region);
    m_regionNamesById.emplace_back(name);
    m_nameToId.emplace(std::move(name), id);
  }

  void AssignCpuPixels(const TextureSpecification &spec,
                       std::vector<std::uint8_t> pixels) {
    ReleaseGpu();
    m_spec = spec;
    m_cpuPixels = std::move(pixels);
  }

protected:
  bool HandleGpuUpload() const override;

private:
  std::vector<math::AtlasRegion> m_regionsById;
  std::vector<std::string> m_regionNamesById;
  std::unordered_map<std::string, RegionId, StringHash, std::equal_to<>>
      m_nameToId;
};

} // namespace engine::resources
