#pragma once

#include "engine/graphics/CommandList.hpp"

#include "glad/gl.h"

#include <cstdint>

namespace engine::graphics {

class GLDevice;
class RenderPass;

class GLCommandList final : public CommandList {
public:
  explicit GLCommandList(GLDevice &device);
  ~GLCommandList() override = default;

  GLCommandList(const GLCommandList &) = delete;
  GLCommandList &operator=(const GLCommandList &) = delete;

  void BeginRenderPass(const RenderPass &pass) override;

  void EndRenderPass() override;

  void SetPipeline(const Pipeline &pipeline) override;

  void
  SetBindGroup(std::uint32_t set, const BindGroup &group,
               std::span<const std::uint32_t> dynamicOffsets = {}) override;

  void SetVertexBuffer(std::uint32_t binding, const Buffer &buffer,
                       std::uint64_t offset = 0) override;

  void SetIndexBuffer(const Buffer &buffer, IndexFormat format,
                      std::uint64_t offset = 0) override;

  void SetViewport(std::uint32_t x, std::uint32_t y, std::uint32_t width,
                   std::uint32_t height) override;

  void SetScissor(std::int32_t x, std::int32_t y, std::uint32_t width,
                  std::uint32_t height) override;

  void Draw(std::uint32_t vertexCount, std::uint32_t firstVertex = 0) override;

  void DrawIndexed(std::uint32_t indexCount, std::uint32_t firstIndex = 0,
                   std::int32_t vertexOffset = 0,
                   std::uint32_t instanceCount = 1,
                   std::uint32_t firstInstance = 0) override;

  void Transition(Texture &texture, ResourceState before,
                  ResourceState after) override;

  void Reset();

private:
  GLDevice &m_device;
  const RenderPass *m_currentPass = nullptr;
  const Pipeline *m_pipeline = nullptr;
  GLenum m_indexType{GL_UNSIGNED_INT};
  std::uint64_t m_indexOffset{0};
};

} // namespace engine::graphics
