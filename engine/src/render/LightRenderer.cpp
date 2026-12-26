#include "engine/render/LightRenderer.hpp"

#include "engine/graphics/BindGroup.hpp"
#include "engine/graphics/BindGroupLayout.hpp"
#include "engine/graphics/Buffer.hpp"
#include "engine/graphics/Device.hpp"

#include "engine/graphics/Enums.hpp"
#include "engine/graphics/RingBuffer.hpp"
#include "engine/graphics/RingBufferRange.hpp"
#include "engine/render/lighting/LightBuffer.hpp"
#include "engine/render/lighting/LightTileCuller.hpp"
#include "engine/utils/Logger.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <span>

namespace engine::render {

namespace {

struct alignas(16) LightParamsGpu {
  glm::mat4 inViewProjection;
  glm::vec4 ambientColor;
  glm::ivec4 lightCounts; // x=point, y=directional, z=spot, w=unused
  glm::ivec4 tileCounts;  // x=tilesX, y=tilesY, z/w unused
  glm::vec4 tileWorldSize;
  glm::vec4 worldOrigin;
};
static_assert(sizeof(LightParamsGpu) == 144, "LightParamsGpu must match std 149 LightParams block");

constexpr std::size_t kPointBytes =
    sizeof(PointLightGpu) * static_cast<std::size_t>(LightBuffer::kMaxPoint);

constexpr std::size_t kDirectionalBytes =
    sizeof(DirectionalLightGpu) * static_cast<std::size_t>(LightBuffer::kMaxDirectional);

constexpr std::size_t kSpotBytes =
    sizeof(SpotLightGpu) * static_cast<std::size_t>(LightBuffer::kMaxSpot);

constexpr std::size_t kParamsBytes = sizeof(LightParamsGpu);

[[nodiscard]] std::size_t AlignUp(std::size_t value, std::size_t alignment) {
  if (alignment <= 1) {
    return value;
  }
  return ((value + alignment - 1) / alignment) * alignment;
}

} // namespace

LightRenderer::LightRenderer() = default;

LightRenderer::~LightRenderer() { Release(); }

void LightRenderer::Init(graphics::Device &device) {
  Release();
  m_device = &device;

  const std::size_t alignment = std::max<std::size_t>(1, device.Info().uniformBufferAlignment);
  const std::size_t framesInFlight = std::max<std::size_t>(1, device.FramesInFlight());
  m_alignment = alignment;

  const std::uint32_t maxTextureSize = std::max<std::uint32_t>(1, device.Info().maxTextureSize);
  const std::uint32_t maxTilesX =
      std::max<std::uint32_t>(1, maxTextureSize / LightTileCuller::kTileSizePx);
  const std::uint32_t maxTilesY =
      std::max<std::uint32_t>(1, maxTextureSize / LightTileCuller::kTileSizePx);

  const std::uint64_t maxTileCount =
      static_cast<std::uint64_t>(maxTilesX) * static_cast<std::uint64_t>(maxTilesY);
  if (maxTileCount > (std::numeric_limits<std::size_t>::max() / sizeof(std::uint32_t)) - 1u) {
    Logger::Error("[LightRenderer] tile grid overflow for max texture size %u", maxTextureSize);
    Release();
    return;
  }

  m_maxTileOffsetCount = static_cast<std::size_t>(maxTileCount) + 1u;

  const std::uint64_t maxIndexCount64 =
      maxTileCount * static_cast<std::uint64_t>(LightBuffer::kMaxPoint);
  if (maxIndexCount64 > std::numeric_limits<std::size_t>::max() / sizeof(std::uint32_t)) {
    Logger::Error("[LightRenderer] tile index worst case overflow for max texture size %u",
                  maxTextureSize);
    Release();
    return;
  }
  m_maxTileIndexCount = static_cast<std::size_t>(maxIndexCount64);

  m_tileOffsetBytes = m_maxTileOffsetCount * sizeof(std::uint32_t);
  m_tileIndexBytes = m_maxTileIndexCount * sizeof(std::uint32_t);

  const std::size_t perFrameBytes =
      AlignUp(kPointBytes, alignment) + AlignUp(kDirectionalBytes, alignment) +
      AlignUp(kSpotBytes, alignment) + AlignUp(m_tileOffsetBytes, alignment) +
      AlignUp(m_tileIndexBytes, alignment) + AlignUp(kParamsBytes, alignment);

  graphics::RingBufferCreateInfo ringInfo;
  ringInfo.size = framesInFlight * (perFrameBytes + alignment);
  ringInfo.debugName = "LightRing";

  m_ring = std::make_unique<graphics::RingBuffer>(device, ringInfo);
  if (!m_ring) {
    Logger::Error("[Render/LightRenderer] failed to create light ring buffer");
    Release();
    return;
  }

  graphics::BindGroupLayoutCreateInfo layoutInfo;
  layoutInfo.debugName = "LightLayout";
  layoutInfo.bindings = {
      {kPointBinding, graphics::BindingType::UniformBuffer, graphics::ShaderStageFlags::Fragment,
       true},
      {kDirectionalBinding, graphics::BindingType::UniformBuffer,
       graphics::ShaderStageFlags::Fragment, true},
      {kSpotBinding, graphics::BindingType::UniformBuffer, graphics::ShaderStageFlags::Fragment,
       true},
      {kTileOffsetBinding, graphics::BindingType::StorageBuffer,
       graphics::ShaderStageFlags::Fragment, true},
      {kTileIndexBinding, graphics::BindingType::StorageBuffer,
       graphics::ShaderStageFlags::Fragment, true},
      {kParamsBinding, graphics::BindingType::UniformBuffer, graphics::ShaderStageFlags::Fragment,
       true},
  };

  m_layout = m_device->CreateBindGroupLayout(layoutInfo);
  if (!m_layout) {
    Logger::Error("[Render/LightRenderer] failed to create bind group layout");
    Release();
    return;
  }

  graphics::BindGroupCreateInfo groupInfo;
  groupInfo.layout = m_layout.get();
  groupInfo.debugName = "LightBindGroup";
  groupInfo.entries = {
      {kPointBinding, &m_ring->GetBuffer(), 0, kPointBytes, nullptr, nullptr},
      {kDirectionalBinding, &m_ring->GetBuffer(), 0, kDirectionalBytes, nullptr, nullptr},
      {kSpotBinding, &m_ring->GetBuffer(), 0, kSpotBytes, nullptr, nullptr},
      {kTileOffsetBinding, &m_ring->GetBuffer(), 0, m_tileOffsetBytes, nullptr, nullptr},
      {kTileIndexBinding, &m_ring->GetBuffer(), 0, m_tileIndexBytes, nullptr, nullptr},
      {kParamsBinding, &m_ring->GetBuffer(), 0, kParamsBytes, nullptr, nullptr},
  };

  m_group = device.CreateBindGroup(groupInfo);
  if (!m_group) {
    Logger::Error("[Render/LightRenderer] failed to create bind group");
    Release();
    return;
  }

  Logger::Info("[LightRenderer] light ring: %zu bytes/frame, %zu frames in flight, "
               "tile grid worst case %ux%u (offsets=%zu, indices=%zu)",
               perFrameBytes, framesInFlight, maxTilesX, maxTilesY, m_maxTileOffsetCount,
               m_maxTileIndexCount);
}

void LightRenderer::Upload(const LightBuffer &buf) {
  if (m_device == nullptr || m_ring == nullptr) {
    return;
  }

  std::span<std::byte> pointBytes;
  std::span<std::byte> directionalBytes;
  std::span<std::byte> spotBytes;
  if (!AcquireRange(kPointBinding, kPointBytes, pointBytes) ||
      !AcquireRange(kDirectionalBinding, kDirectionalBytes, directionalBytes) ||
      !AcquireRange(kSpotBinding, kSpotBytes, spotBytes)) {
    return;
  }

  std::memset(pointBytes.data(), 0, pointBytes.size());
  std::memset(directionalBytes.data(), 0, directionalBytes.size());
  std::memset(spotBytes.data(), 0, spotBytes.size());

  const int pointCount = std::clamp(buf.pointCount, 0, LightBuffer::kMaxPoint);
  if (pointCount > 0) {
    std::memcpy(pointBytes.data(), buf.points,
                sizeof(PointLightGpu) * static_cast<std::size_t>(pointCount));
  }

  const int directionalCount = std::clamp(buf.directionalCount, 0, LightBuffer::kMaxDirectional);
  if (directionalCount > 0) {
    std::memcpy(directionalBytes.data(), buf.directional,
                sizeof(DirectionalLightGpu) * static_cast<std::size_t>(directionalCount));
  }

  const int spotCount = std::clamp(buf.spotCount, 0, LightBuffer::kMaxSpot);
  if (spotCount > 0) {
    std::memcpy(spotBytes.data(), buf.spots,
                sizeof(SpotLightGpu) * static_cast<std::size_t>(spotCount));
  }
}

void LightRenderer::UploadTileGrid(const std::uint32_t *offsets, std::size_t offsetCount,
                                   const std::uint32_t *indices, std::size_t indexCount) {
  if (m_device == nullptr || m_ring == nullptr) {
    return;
  }

  if (offsetCount > m_maxTileOffsetCount || indexCount > m_maxTileIndexCount) {
    Logger::Error("[Renderer/LightRenderer] tile grid exceeds preallocated worst case: "
                  "offset %zu > %zu or indices %zu > %zu",
                  offsetCount, m_maxTileOffsetCount, indexCount, m_maxTileIndexCount);
    return;
  }

  std::span<std::byte> offsetBytes;
  std::span<std::byte> indexBytes;
  if (!AcquireRange(kTileOffsetBinding, m_tileOffsetBytes, offsetBytes) ||
      !AcquireRange(kTileIndexBinding, m_tileIndexBytes, indexBytes)) {
    return;
  }

  if (offsetCount > 0 && offsets != nullptr) {
    std::memcpy(offsetBytes.data(), offsets, offsetCount * sizeof(std::uint32_t));
  }
  if (indexCount > 0 && indices != nullptr) {
    std::memcpy(indexBytes.data(), indices, indexCount * sizeof(std::uint32_t));
  }
}

void LightRenderer::UploadParams(const glm::mat4 &inViewProjection, const math::Color &ambientColor,
                                 int pointCount, int directionalCount, int spotCount,
                                 std::uint32_t tileCountX, std::uint32_t tileCountY,
                                 const glm::vec2 &tileWorldSize, const glm::vec2 &worldOrigin) {
  if (m_device == nullptr || m_ring == nullptr) {
    return;
  }

  LightParamsGpu params{};
  params.inViewProjection = inViewProjection;
  params.ambientColor = ambientColor.withAlpha(0.0f).toVec4();
  params.lightCounts = {pointCount, directionalCount, spotCount, 0};
  params.tileCounts = {static_cast<int>(tileCountX), static_cast<int>(tileCountY), 0, 0};
  params.tileWorldSize = {tileWorldSize.x, tileWorldSize.y, 0.0f, 0.0f};
  params.worldOrigin = {worldOrigin.x, worldOrigin.y, 0.0f, 0.0f};

  std::span<std::byte> paramsBytes;
  if (!AcquireRange(kParamsBinding, kParamsBytes, paramsBytes)) {
    return;
  }
  static_assert(sizeof(params) == kParamsBytes);
  std::memcpy(paramsBytes.data(), &params, sizeof(params));
}

void LightRenderer::OnFrameCompleted(std::uint64_t frameIndex) {
  if (m_ring) {
    m_ring->OnFrameCompleted(frameIndex);
  }
}

void LightRenderer::Release() {
  m_ring.reset();
  m_layout.reset();
  m_group.reset();
  m_device = nullptr;
  m_alignment = 1;
  m_tileOffsetBytes = 0;
  m_tileIndexBytes = 0;
  m_maxTileOffsetCount = 0;
  m_maxTileIndexCount = 0;
  m_dynamicOffsets.fill(0);
}

bool LightRenderer::AcquireRange(std::uint32_t binding, std::size_t size,
                                 std::span<std::byte> &outBytes) {
  if (m_ring == nullptr || binding >= m_dynamicOffsets.size()) {
    return false;
  }

  graphics::RingBufferRange range = m_ring->Acquire(size, m_alignment);
  outBytes = range.Span();
  if (outBytes.size() < size) {
    Logger::Error("[Renderer/LightRenderer] ring range for binding %u too small: got %zu, need %zu",
                  binding, outBytes.size(), size);
  }
  if (range.Offset() > std::numeric_limits<std::uint32_t>::max()) {
    Logger::Error("[Render/LightRenderer] ring offset %zu exceeds uint32 for binding %u",
                  range.Offset(), binding);
    return false;
  }

  m_dynamicOffsets[binding] = static_cast<std::uint32_t>(range.Offset());

  return true;
}

} // namespace engine::render
