#pragma once

#include "engine/render/texture/Texture.hpp"
#include "imgui.h"

#include <cstddef>
#include <cstdint>
#include <memory>

#include <glm/glm.hpp>
#include <unordered_map>
#include <vector>

struct ImDrawData;

namespace engine::graphics {
class BindGroup;
class BindGroupLayout;
class CommandList;
class Device;
class Pipeline;
class RingBuffer;
class Sampler;
} // namespace engine::graphics

namespace engine::render {

class ImGuiRenderer {
public:
  static constexpr std::size_t kMaxVerticesPerFrame = 64 * 1024;
  static constexpr std::size_t kMaxIndicesPerFrame = 128 * 1024;

  ImGuiRenderer();
  ~ImGuiRenderer();

  ImGuiRenderer(const ImGuiRenderer &) = delete;
  ImGuiRenderer &operator=(const ImGuiRenderer &) = delete;

  void Init(graphics::Device &device, const graphics::BindGroupLayout &projectionLayout,
            const graphics::BindGroupLayout &textureLayout);

  void UploadFontAtlas();

  void EnsureFontAtlasReady();

  ImTextureID RegisterTexture(const Texture *texture);

  void UnregisterTexture(ImTextureID id);

  void Release();

  void Submit(graphics::CommandList &cmd, const graphics::Pipeline &pipeline,
              const ImDrawData &drawData, int fbWidth, int fbHeight);

  void OnFrameCompleted(std::uint64_t frameIndex);

  [[nodiscard]] bool IsInitialized() const noexcept { return m_device != nullptr; }

private:
  struct ImGuiTextureEntry {
    std::unique_ptr<Texture> texture;
    std::unique_ptr<graphics::BindGroup> group;
    bool ownedByRenderer{false};
  };

  struct RetiredTextureEntry {
    ImGuiTextureEntry entry;
    std::uint64_t retireAfterFrame{0};
  };

  [[nodiscard]] std::uint32_t AcquireProjectionOffset(const glm::mat4 &projection);
  [[nodiscard]] ImTextureID AllocateTextureId() noexcept;
  [[nodiscard]] bool IsFontAtlasReady() const;

  void RetireEntry(ImGuiTextureEntry entry);
  void CollectRetired();

  graphics::Device *m_device = nullptr;
  const graphics::BindGroupLayout *m_projectionLayout = nullptr;
  const graphics::BindGroupLayout *m_textureLayout = nullptr;

  std::unique_ptr<graphics::RingBuffer> m_projectionRing;
  std::unique_ptr<graphics::BindGroup> m_projectionGroup;
  std::unique_ptr<graphics::RingBuffer> m_geometryRing; // vertices + indices per frame

  std::unordered_map<ImTextureID, ImGuiTextureEntry> m_textures;
  std::vector<RetiredTextureEntry> m_retiredTextures;

  ImTextureID m_fontTextureId = 0;
  ImTextureID m_nextTextureId = 0;
  bool m_fontAtlasDirty = true;
};

} // namespace engine::render
