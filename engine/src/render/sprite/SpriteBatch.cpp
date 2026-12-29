#include "engine/render/sprite/SpriteBatch.hpp"

#include "engine/graphics/BindGroup.hpp"
#include "engine/graphics/Buffer.hpp"
#include "engine/graphics/CommandList.hpp"
#include "engine/graphics/Device.hpp"
#include "engine/graphics/Enums.hpp"
#include "engine/graphics/Pipeline.hpp"
#include "engine/graphics/RingBuffer.hpp"
#include "engine/graphics/Texture.hpp"
#include "engine/render/sprite/SpriteDrawList.hpp"
#include "engine/render/texture/Texture.hpp"
#include "engine/utils/Logger.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <span>

namespace engine::render {

namespace {
// clang-format off
  constexpr float kCorners[] = {
    -0.5f, -0.5f,
    0.5f, -0.5f,
    0.5f, 0.5f,
    -0.5f, 0.5f
  };

  constexpr std::uint16_t kIndices[] = {
    0, 1, 2, 2, 3, 0
  };
// clang-format on
} // namespace

SpriteBatch::SpriteBatch() = default;

SpriteBatch::~SpriteBatch() { Release(); }

void SpriteBatch::Init(graphics::Device &device, const graphics::BindGroupLayout &textureLayout,
                       const Texture *defaultTexture, std::size_t maxInstances) {
  Release();

  m_device = &device;
  m_textureLayout = &textureLayout;
  m_defaultTexture = defaultTexture;
  m_maxInstances = std::max<std::size_t>(1, maxInstances);

  graphics::BufferCreateInfo cornerInfo;
  cornerInfo.capacity = sizeof(kCorners);
  cornerInfo.usage = graphics::BufferUsage::Vertex;
  cornerInfo.initData = kCorners;
  cornerInfo.debugName = "SpriteCornerVbo";
  m_cornerVbo = device.CreateBuffer(cornerInfo);

  graphics::BufferCreateInfo indexInfo;
  indexInfo.capacity = sizeof(kIndices);
  indexInfo.usage = graphics::BufferUsage::Index;
  indexInfo.initData = kIndices;
  indexInfo.debugName = "SpriteIndicesIbo";
  m_indexIbo = device.CreateBuffer(indexInfo);

  const std::size_t framesInFlight = std::max<std::size_t>(1, device.FramesInFlight());
  const std::size_t alignment = std::max<std::size_t>(1, device.Info().uniformBufferAlignment);
  const std::size_t maxBytes = m_maxInstances * sizeof(SpriteInstance);

  graphics::RingBufferCreateInfo ringInfo;
  ringInfo.size = framesInFlight * (maxBytes + alignment);
  ringInfo.usage = graphics::BufferUsage::Vertex | graphics::BufferUsage::CpuWritable;
  ringInfo.debugName = "SpriteInstanceRing";
  m_instanceRing = std::make_unique<graphics::RingBuffer>(device, ringInfo);
}

void SpriteBatch::Release() {
  InvalidateTextureGroups();
  Reset();
  m_instanceRing.reset();
  m_indexIbo.reset();
  m_cornerVbo.reset();
  m_device = nullptr;
  m_textureLayout = nullptr;
  m_defaultTexture = nullptr;
  m_maxInstances = 0;
}

void SpriteBatch::Begin(const glm::mat4 &viewProjection) {
  Reset();
  if (!m_device || !m_instanceRing || m_maxInstances == 0)
    return;

  const std::size_t maxBytes = m_maxInstances * sizeof(SpriteInstance);
  auto frameRange = m_instanceRing->Acquire(maxBytes, m_device->Info().uniformBufferAlignment);
  m_instanceSpan = frameRange.Span();
  m_sliceOffset = static_cast<std::uint32_t>(frameRange.Offset());
}

void SpriteBatch::Reset() {
  m_groups.clear();
  m_instanceCount = 0;
  m_instanceSpan = {};
  m_sliceOffset = 0;
  m_lastDrawCalls = 0;
  m_lastInstanceCount = 0;
}

void SpriteBatch::DrawInstances(const SpriteInstance *data, std::size_t count,
                                const Texture *texture) {
  if (data == nullptr || count == 0)
    return;

  if (m_instanceSpan.data() == nullptr || m_maxInstances == 0) {
    Logger::Error("[Render/SpriteBatch] DrawInstances called before Begin/Init");
    return;
  }

  if (count > m_maxInstances - m_instanceCount) {
    Logger::Error(
        "[Render/SpriteBatch] instance capacity exceeded: have %u, requested %zu, max %zu",
        static_cast<unsigned>(m_instanceCount), count, m_maxInstances);
    std::abort();
  }

  const std::size_t byteOffset = static_cast<std::size_t>(m_instanceCount) * sizeof(SpriteInstance);
  std::memcpy(m_instanceSpan.data() + byteOffset, data, count * sizeof(SpriteInstance));

  m_groups.push_back({m_instanceCount, static_cast<std::uint32_t>(count), texture});
  m_instanceCount += static_cast<std::uint32_t>(count);
  m_lastInstanceCount = m_instanceCount;
}

void SpriteBatch::Submit(graphics::CommandList &cmd, const graphics::Pipeline &pipeline,
                         const graphics::BindGroup &frameGroup, std::uint32_t frameOffset) {
  m_lastDrawCalls = 0;
  if (!m_device || !m_instanceRing || !m_cornerVbo || !m_indexIbo || m_groups.empty())
    return;

  cmd.SetPipeline(pipeline);
  cmd.SetBindGroup(0, frameGroup, std::span<const std::uint32_t>(&frameOffset, 1));
  cmd.SetVertexBuffer(0, *m_cornerVbo);
  cmd.SetVertexBuffer(1, m_instanceRing->GetBuffer(), m_sliceOffset);
  cmd.SetIndexBuffer(*m_indexIbo, graphics::IndexFormat::UInt16);

  for (const auto group : m_groups) {
    graphics::BindGroup *textureGroup = GetOrCreateTextureGroup(group.texture);
    if (textureGroup == nullptr) {
      continue;
    }

    cmd.SetBindGroup(1, *textureGroup);
    cmd.DrawIndexed(6, 0, 0, group.count, group.firstInstance);
    ++m_lastDrawCalls;
  }
}

void SpriteBatch::InvalidateTextureGroups() { m_textureGroups.clear(); }

void SpriteBatch::OnFrameCompleted(std::uint64_t frameIndex) {
  if (m_instanceRing)
    m_instanceRing->OnFrameCompleted(frameIndex);

  m_groups.clear();
  m_instanceCount = 0;
  m_instanceSpan = {};
  m_sliceOffset = 0;
}

graphics::BindGroup *SpriteBatch::GetOrCreateTextureGroup(const Texture *texture) {
  if (!m_device || !m_textureLayout)
    return nullptr;

  const Texture *resolved = (texture != nullptr && texture->IsValid()) ? texture : m_defaultTexture;
  if (resolved == nullptr || !resolved->IsValid()) {
    return nullptr;
  }

  graphics::Texture *gpuTexture = resolved->GetTexture();
  graphics::Sampler *gpuSampler = resolved->GetSampler();
  if (gpuTexture == nullptr || gpuSampler == nullptr) {
    return nullptr;
  }

  auto it = m_textureGroups.find(resolved);
  if (it != m_textureGroups.end()) {
    return it->second.get();
  }

  graphics::BindGroupCreateInfo groupInfo;
  groupInfo.layout = m_textureLayout;
  groupInfo.debugName = "SpriteTextureBindGroup";
  groupInfo.entries.push_back({0, nullptr, 0, 0, gpuTexture, gpuSampler});

  auto group = m_device->CreateBindGroup(groupInfo);
  graphics::BindGroup *raw = group.get();
  m_textureGroups.emplace(resolved, std::move(group));
  return raw;
}

} // namespace engine::render
