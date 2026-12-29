#pragma once

#include "engine/render/texture/Texture.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>

#include <glm/glm.hpp>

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

  void Release();

  void Submit(graphics::CommandList &cmd, const graphics::Pipeline &pipeline,
              const ImDrawData &drawData, int fbWidth, int fbHeight);

  void OnFrameCompleted(std::uint64_t frameIndex);

  [[nodiscard]] bool IsInitialized() const noexcept { return m_device != nullptr; }

private:
  [[nodiscard]] std::uint32_t AcquireProjectionOffset(const glm::mat4 &projection);

  graphics::Device *m_device = nullptr;
  const graphics::BindGroupLayout *m_projectionLayout = nullptr;
  const graphics::BindGroupLayout *m_textureLayout = nullptr;

  std::unique_ptr<graphics::RingBuffer> m_projectionRing;
  std::unique_ptr<graphics::BindGroup> m_projectionGroup;
  std::unique_ptr<graphics::RingBuffer> m_geometryRing; // vertices + indices per frame

  std::unique_ptr<Texture> m_fontTexture;
  std::unique_ptr<graphics::BindGroup> m_fontGroup;
};

} // namespace engine::render
