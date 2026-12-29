#include "engine/render/pipeline/FullscreenQuad.hpp"

#include "engine/graphics/BindGroup.hpp"
#include "engine/graphics/Buffer.hpp"
#include "engine/graphics/CommandList.hpp"
#include "engine/graphics/Device.hpp"
#include "engine/graphics/Enums.hpp"
#include "engine/graphics/Pipeline.hpp"

namespace engine::render {

namespace {
// clang-format off
  constexpr float kPositions[] = {
    -1.0f, -1.0f, // 0 bottom-left
    1.0f, -1.0f, // 1 bottom-right
    1.0f,  1.0f, // 2 top-right
    -1.0f,  1.0f, // 3 top-left
  };
// clang-format on
constexpr std::uint32_t kIndices[] = {0, 1, 2, 0, 2, 3};
} // namespace

FullscreenQuad::FullscreenQuad() = default;

FullscreenQuad::~FullscreenQuad() { Release(); }

void FullscreenQuad::Init(graphics::Device &device) {
  graphics::BufferCreateInfo vboInfo;
  vboInfo.capacity = sizeof(kPositions);
  vboInfo.usage = graphics::BufferUsage::Vertex;
  vboInfo.initData = kPositions;
  vboInfo.debugName = "FullscreenQuadVbo";
  m_vbo = device.CreateBuffer(vboInfo);

  graphics::BufferCreateInfo iboInfo;
  iboInfo.capacity = sizeof(kIndices);
  iboInfo.usage = graphics::BufferUsage::Index;
  iboInfo.initData = kIndices;
  iboInfo.debugName = "FullscreenQuadIbo";
  m_ibo = device.CreateBuffer(iboInfo);

  m_indexCount = sizeof(kIndices) / sizeof(kIndices[0]);
}

void FullscreenQuad::Release() {
  m_vbo.reset();
  m_ibo.reset();
  m_indexCount = 0;
}

void FullscreenQuad::Submit(graphics::CommandList &cmd, const graphics::Pipeline &pipeline,
                            const graphics::BindGroup &bindGroup,
                            std::span<const std::uint32_t> dynamicOffsets) const {
  if (!m_vbo || !m_ibo || m_indexCount == 0) {
    return;
  }

  cmd.SetPipeline(pipeline);
  cmd.SetBindGroup(0, bindGroup, dynamicOffsets);
  cmd.SetVertexBuffer(0, *m_vbo);
  cmd.SetIndexBuffer(*m_ibo, graphics::IndexFormat::UInt32);
  cmd.DrawIndexed(m_indexCount);
}
} // namespace engine::render
