#pragma once

#include <cstdint>
#include <memory>
#include <span>

namespace engine::graphics {
class BindGroup;
class Buffer;
class CommandList;
class Device;
class Pipeline;
} // namespace engine::graphics

namespace engine::render {

/**
 * A single NDC-space triangle-pair with attribute location 0 = vec2 position.
 * Fragment shaders compute UV = aPos * 0.5 + 0.5.
 */
class FullscreenQuad {
public:
  FullscreenQuad();
  ~FullscreenQuad();
  FullscreenQuad(const FullscreenQuad &) = delete;
  FullscreenQuad &operator=(const FullscreenQuad &) = delete;

  void Init(graphics::Device &device);
  void Release();

  [[nodiscard]] bool IsValid() const { return m_vbo != nullptr && m_ibo != nullptr; }

  void Submit(graphics::CommandList &cmd, const graphics::Pipeline &pipeline,
              const graphics::BindGroup &bindGroup,
              std::span<const std::uint32_t> dynamicOffsets = {}) const;

private:
  std::unique_ptr<graphics::Buffer> m_vbo;
  std::unique_ptr<graphics::Buffer> m_ibo;

  std::uint32_t m_indexCount = 0;
};

} // namespace engine::render
