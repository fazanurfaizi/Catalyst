#pragma once

#include "engine/assets/core/AssetHandle.hpp"
#include "engine/math/Color.hpp"
#include "engine/render/sprite/SpriteDrawList.hpp"
#include "engine/render/text/Font.hpp"
#include "engine/render/text/TextAlignment.hpp"
#include "engine/resources/FontAsset.hpp"
#include "glm/ext/matrix_float4x4.hpp"

#include <cstddef>
#include <cstdint>
#include <glm/glm.hpp>
#include <memory>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

namespace engine::asset {
class FontImportResult;
}

namespace engine::resources {
class FontAsset;
}

namespace engine::graphics {
class Device;
class BindGroup;
class BindGroupLayout;
class Buffer;
class CommandList;
class Pipeline;
class RingBuffer;
} // namespace engine::graphics

namespace engine::render {

class TextRenderer {
public:
  static constexpr std::uint32_t kMaxProjectionSlices = 4;
  static constexpr std::size_t kDefaultMaxGlyphs = 16384;

  TextRenderer();
  ~TextRenderer();

  TextRenderer(const TextRenderer &) = delete;
  TextRenderer &operator=(const TextRenderer &) = delete;

  void Init(graphics::Device &device, const graphics::BindGroupLayout &projectionLayout,
            const graphics::BindGroupLayout &textureLayout,
            std::size_t maxGlypghs = kDefaultMaxGlyphs);

  void BeginFrame();
  void Release();

  void Draw(const resources::FontAsset &font, const std::string &text, const glm::vec2 &position,
            float scale, const math::Color &color, const glm::mat4 &projection,
            float maxWidth = 0.0f, TextAlignment alignment = TextAlignment::Left);

  void Submit(graphics::CommandList &cmd, const graphics::Pipeline &pipeline);

  void InvalidateFontGroups();

  void OnFrameCompleted(std::uint64_t frameIndex);

  [[nodiscard]] bool HasPending() const noexcept { return !m_groups.empty(); }
  [[nodiscard]] std::uint32_t LastDrawCalls() const noexcept { return m_lastDrawCalls; }
  [[nodiscard]] std::uint32_t LastInstanceCount() const noexcept { return m_lastInstanceCount; }

private:
  struct FontCacheEntry {
    std::shared_ptr<const asset::FontImportResult> cpu;
    std::unique_ptr<Font> gpu;
    std::unique_ptr<graphics::BindGroup> atlasGroup;

    FontCacheEntry() = default;
    ~FontCacheEntry();
    FontCacheEntry(const FontCacheEntry &) = delete;
    FontCacheEntry &operator=(const FontCacheEntry &) = delete;
    FontCacheEntry(FontCacheEntry &&) noexcept;
    FontCacheEntry &operator=(FontCacheEntry &&) noexcept;
  };

  struct RetiredFontEntry {
    FontCacheEntry entry;
    std::uint32_t framesRemaining{0};
  };

  struct RetireGroup {
    std::unique_ptr<graphics::BindGroup> group;
    std::uint32_t framesRemaining{0};
  };

  struct Group {
    std::uint32_t firstInstance{0};
    std::uint32_t count{0};
    const graphics::BindGroup *atlasGroup{nullptr};
    std::uint32_t projectionOffset{0};
  };

  [[nodiscard]] FontCacheEntry *GetOrUploadFont(const resources::FontAsset &fontAsset);
  [[nodiscard]] graphics::BindGroup *GetOrCreateAtlasGroup(FontCacheEntry &entry);
  [[nodiscard]] std::uint32_t AcquireProjectionOffset(const glm::mat4 &projection);
  [[nodiscard]] std::uint32_t DeferredFrames() const noexcept;

  void RetireActiveFont(FontCacheEntry &entry);

  graphics::Device *m_device = nullptr;
  const graphics::BindGroupLayout *m_projectionLayout = nullptr;
  const graphics::BindGroupLayout *m_textureLayout = nullptr;

  std::unique_ptr<graphics::Buffer> m_cornerVbo;
  std::unique_ptr<graphics::Buffer> m_indexIbo;
  std::unique_ptr<graphics::RingBuffer> m_instanceRing;
  std::unique_ptr<graphics::RingBuffer> m_projectionRing;
  std::unique_ptr<graphics::BindGroup> m_projectionGroup;

  std::span<std::byte> m_instanceSpan;
  std::uint32_t m_sliceOffset = 0;
  std::size_t m_maxInstances = 0;
  std::uint32_t m_instanceCount = 0;

  std::unordered_map<asset::AssetHandle, FontCacheEntry> m_fontCache;
  std::vector<RetiredFontEntry> m_retiredFonts;
  std::vector<RetireGroup> m_retiredGroups;

  std::vector<SpriteInstance> m_scratchInstances;
  std::vector<Group> m_groups;

  glm::mat4 m_lastProjection{1.0f};
  std::uint32_t m_currentProjectionOffset = 0;
  std::uint32_t m_projectionSliceCount = 0;
  bool m_hasProjection = false;

  std::uint32_t m_lastDrawCalls = 0;
  std::uint32_t m_lastInstanceCount = 0;
};

} // namespace engine::render
