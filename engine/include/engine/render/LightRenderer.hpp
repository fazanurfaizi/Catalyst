#pragma once

#include "engine/math/Color.hpp"
#include "engine/render/lighting/LightBuffer.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>

namespace engine::graphics {
class Device;
class BindGroup;
class BindGroupLayout;
class RingBuffer;
} // namespace engine::graphics

namespace engine::render {

class LightRenderer {
public:
  static constexpr std::uint32_t kPointBinding = 0;
  static constexpr std::uint32_t kDirectionalBinding = 1;
  static constexpr std::uint32_t kSpotBinding = 2;
  static constexpr std::uint32_t kTileOffsetBinding = 3;
  static constexpr std::uint32_t kTileIndexBinding = 4;
  static constexpr std::uint32_t kParamsBinding = 5;
  static constexpr std::size_t kBindingCount = 6;

  LightRenderer();
  ~LightRenderer();
  LightRenderer(const LightRenderer &) = delete;
  LightRenderer &operator=(const LightRenderer &) = delete;

  void Init(graphics::Device &device);
  void Release();

  void Upload(const LightBuffer &buf);

  void UploadTileGrid(const std::uint32_t *offsets, std::size_t offsetCount,
                      const std::uint32_t *indices, std::size_t indexCount);

  void UploadParams(const glm::mat4 &inViewProjection, const math::Color &ambientColor,
                    int pointCount, int directionalCount, int spotCount, std::uint32_t tileCountX,
                    std::uint32_t tileCountY, const glm::vec2 &tileWorldSize,
                    const glm::vec2 &worldOrigin);

  void OnFrameCompleted(std::uint64_t frameIndex);

  [[nodiscard]] std::span<const std::uint32_t> DynamicOffsets() const { return m_dynamicOffsets; }

  [[nodiscard]] graphics::BindGroupLayout *Layout() const { return m_layout.get(); }
  [[nodiscard]] graphics::BindGroup *Group() const { return m_group.get(); }

private:
  bool AcquireRange(std::uint32_t binding, std::size_t size, std::span<std::byte> &outBytes);

  graphics::Device *m_device = nullptr;

  std::unique_ptr<graphics::BindGroupLayout> m_layout;
  std::unique_ptr<graphics::BindGroup> m_group;
  std::unique_ptr<graphics::RingBuffer> m_ring;

  std::size_t m_alignment = 1;
  std::size_t m_tileOffsetBytes = 0;
  std::size_t m_tileIndexBytes = 0;
  std::size_t m_maxTileOffsetCount = 0;
  std::size_t m_maxTileIndexCount = 0;

  std::array<std::uint32_t, kBindingCount> m_dynamicOffsets;
};

} // namespace engine::render
