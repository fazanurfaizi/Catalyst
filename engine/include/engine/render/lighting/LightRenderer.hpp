#pragma once

#include "engine/render/lighting/LightBuffer.hpp"

#include <cstddef>
#include <cstdint>
#include <glm/glm.hpp>
#include <memory>

namespace engine::graphics {
class Device;
class Buffer;
class BindGroup;
class BindGroupLayout;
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

  LightRenderer();
  ~LightRenderer();
  LightRenderer(const LightRenderer &) = delete;
  LightRenderer &operator=(const LightRenderer &) = delete;

  void Init(graphics::Device &device);

  void Upload(const LightBuffer &buf);

  void UploadTileGrid(const std::uint32_t *offsets, std::size_t offsetCount,
                      const std::uint32_t *indices, std::size_t indexCount);

  void UploadParams(const glm::mat4 &inViewProjection,
                    const glm::vec3 &ambientColor, int pointCount,
                    int directionalCount, int spotCount,
                    std::uint32_t tileCountX, std::uint32_t tileCountY,
                    const glm::vec2 &tileWorldSize,
                    const glm::vec2 &worldOrigin);

  [[nodiscard]] graphics::BindGroupLayout *Layout() const {
    return m_layout.get();
  }
  [[nodiscard]] graphics::BindGroup *Group() const { return m_group.get(); }

private:
  void RebuildGroup();
  bool EnsureStorageBuffer(std::unique_ptr<graphics::Buffer> &buffer,
                           std::size_t &capacity, std::size_t needed,
                           const char *debugName);

  graphics::Device *m_device = nullptr;
  std::unique_ptr<graphics::BindGroupLayout> m_layout;
  std::unique_ptr<graphics::BindGroup> m_group;

  std::unique_ptr<graphics::Buffer> m_pointUbo;
  std::unique_ptr<graphics::Buffer> m_directionalUbo;
  std::unique_ptr<graphics::Buffer> m_spotUbo;
  std::unique_ptr<graphics::Buffer> m_paramsUbo;
  std::unique_ptr<graphics::Buffer> m_tileOffsetSsbo;
  std::unique_ptr<graphics::Buffer> m_tileIndexSsbo;

  std::size_t m_tileOffsetCap = 0;
  std::size_t m_tileIndexCap = 0;
};

} // namespace engine::render
