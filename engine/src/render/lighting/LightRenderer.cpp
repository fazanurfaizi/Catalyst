#include "engine/render/lighting/LightRenderer.hpp"

#include "engine/graphics/BindGroup.hpp"
#include "engine/graphics/BindGroupLayout.hpp"
#include "engine/graphics/Buffer.hpp"
#include "engine/graphics/Device.hpp"
#include "engine/utils/Logger.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>

namespace engine::render {

namespace {

struct alignas(16) LightParamsGpu {
  glm::mat4 inViewProjection;
  glm::vec4 ambientColor;
  glm::ivec4 lightCounts; // x=point, y=directional, z=spot, w=unused
  glm::uvec4 tileCounts;  // x=tilesX, y=tilesY, z/w unused
  glm::vec4 tileWorldSize;
  glm::vec4 worldOrigin;
};
static_assert(sizeof(LightParamsGpu) == 144,
              "LightParamsGpu must match std140 LightParams block");

std::unique_ptr<graphics::Buffer> CreateUniformBuffer(graphics::Device &device,
                                                      std::size_t capacity,
                                                      const char *debugName) {
  graphics::BufferCreateInfo info;
  info.capacity = capacity;
  info.usage = graphics::BufferUsage::Uniform;
  info.debugName = debugName;
  return device.CreateBuffer(info);
}

} // namespace

LightRenderer::LightRenderer() = default;

LightRenderer::~LightRenderer() = default;

void LightRenderer::Init(graphics::Device &device) {
  m_device = &device;

  m_pointUbo = CreateUniformBuffer(
      device, sizeof(PointLightGpu) * LightBuffer::kMaxPoint, "LightPoints");
  m_directionalUbo = CreateUniformBuffer(
      device, sizeof(DirectionalLightGpu) * LightBuffer::kMaxDirectional,
      "LightDirectional");
  m_spotUbo = CreateUniformBuffer(
      device, sizeof(SpotLightGpu) * LightBuffer::kMaxSpot, "LightSpots");
  m_paramsUbo =
      CreateUniformBuffer(device, sizeof(LightParamsGpu), "LightParams");

  EnsureStorageBuffer(m_tileOffsetSsbo, m_tileOffsetCap, sizeof(std::uint32_t),
                      "LightTileOffsets");
  EnsureStorageBuffer(m_tileIndexSsbo, m_tileIndexCap, sizeof(std::uint32_t),
                      "LightTileIndices");

  graphics::BindGroupLayoutCreateInfo layoutInfo;
  layoutInfo.debugName = "LightLayout";
  layoutInfo.bindings = {
      {kPointBinding, graphics::BindingType::UniformBuffer,
       graphics::ShaderStageFlags::Fragment, false},
      {kDirectionalBinding, graphics::BindingType::UniformBuffer,
       graphics::ShaderStageFlags::Fragment, false},
      {kSpotBinding, graphics::BindingType::UniformBuffer,
       graphics::ShaderStageFlags::Fragment, false},
      {kTileOffsetBinding, graphics::BindingType::StorageBuffer,
       graphics::ShaderStageFlags::Fragment, false},
      {kTileIndexBinding, graphics::BindingType::StorageBuffer,
       graphics::ShaderStageFlags::Fragment, false},
      {kParamsBinding, graphics::BindingType::UniformBuffer,
       graphics::ShaderStageFlags::Fragment, false},
  };
  m_layout = device.CreateBindGroupLayout(layoutInfo);
  RebuildGroup();
}

void LightRenderer::RebuildGroup() {
  if (!m_device || !m_layout)
    return;

  graphics::BindGroupCreateInfo info;
  info.layout = m_layout.get();
  info.debugName = "LightBindGroup";
  info.entries = {
      {kPointBinding, m_pointUbo.get(), 0, m_pointUbo->Capacity(), nullptr,
       nullptr},
      {kDirectionalBinding, m_directionalUbo.get(), 0,
       m_directionalUbo->Capacity(), nullptr, nullptr},
      {kSpotBinding, m_spotUbo.get(), 0, m_spotUbo->Capacity(), nullptr,
       nullptr},
      {kTileOffsetBinding, m_tileOffsetSsbo.get(), 0,
       m_tileOffsetSsbo->Capacity(), nullptr, nullptr},
      {kTileIndexBinding, m_tileIndexSsbo.get(), 0,
       m_tileIndexSsbo->Capacity(), nullptr, nullptr},
      {kParamsBinding, m_paramsUbo.get(), 0, m_paramsUbo->Capacity(), nullptr,
       nullptr},
  };
  m_group = m_device->CreateBindGroup(info);
}

bool LightRenderer::EnsureStorageBuffer(std::unique_ptr<graphics::Buffer> &buffer,
                                        std::size_t &capacity,
                                        std::size_t needed,
                                        const char *debugName) {
  if (buffer != nullptr && needed <= capacity)
    return false;

  std::size_t newCapacity =
      (capacity == 0) ? std::max<std::size_t>(needed, 1) : capacity;
  while (newCapacity < needed)
    newCapacity *= 2;

  graphics::BufferCreateInfo info;
  info.capacity = newCapacity;
  info.usage = graphics::BufferUsage::Storage;
  info.debugName = debugName;
  buffer = m_device->CreateBuffer(info);
  capacity = newCapacity;
  return true;
}

void LightRenderer::Upload(const LightBuffer &buf) {
  if (!m_device)
    return;

  if (buf.pointCount > 0) {
    m_pointUbo->SetData(
        0, sizeof(PointLightGpu) * static_cast<std::size_t>(buf.pointCount),
        buf.points);
  }
  if (buf.directionalCount > 0) {
    m_directionalUbo->SetData(
        0,
        sizeof(DirectionalLightGpu) *
            static_cast<std::size_t>(buf.directionalCount),
        buf.directional);
  }
  if (buf.spotCount > 0) {
    m_spotUbo->SetData(
        0, sizeof(SpotLightGpu) * static_cast<std::size_t>(buf.spotCount),
        buf.spots);
  }
}

void LightRenderer::UploadTileGrid(const std::uint32_t *offsets,
                                   std::size_t offsetCount,
                                   const std::uint32_t *indices,
                                   std::size_t indexCount) {
  if (!m_device)
    return;

  const std::size_t offsetBytes =
      std::max<std::size_t>(1, offsetCount) * sizeof(std::uint32_t);
  const std::size_t indexBytes =
      std::max<std::size_t>(1, indexCount) * sizeof(std::uint32_t);

  const bool offsetChanged = EnsureStorageBuffer(
      m_tileOffsetSsbo, m_tileOffsetCap, offsetBytes, "LightTileOffsets");
  const bool indexChanged = EnsureStorageBuffer(
      m_tileIndexSsbo, m_tileIndexCap, indexBytes, "LightTileIndices");
  if (offsetChanged || indexChanged)
    RebuildGroup();

  if (offsetCount > 0 && offsets != nullptr) {
    m_tileOffsetSsbo->SetData(0, offsetCount * sizeof(std::uint32_t), offsets);
  }
  if (indexCount > 0 && indices != nullptr) {
    m_tileIndexSsbo->SetData(0, indexCount * sizeof(std::uint32_t), indices);
  }
}

void LightRenderer::UploadParams(const glm::mat4 &inViewProjection,
                                 const glm::vec3 &ambientColor, int pointCount,
                                 int directionalCount, int spotCount,
                                 std::uint32_t tileCountX,
                                 std::uint32_t tileCountY,
                                 const glm::vec2 &tileWorldSize,
                                 const glm::vec2 &worldOrigin) {
  if (!m_device)
    return;

  LightParamsGpu params{};
  params.inViewProjection = inViewProjection;
  params.ambientColor = {ambientColor.x, ambientColor.y, ambientColor.z, 0.0f};
  params.lightCounts = {pointCount, directionalCount, spotCount, 0};
  params.tileCounts = {tileCountX, tileCountY, 0u, 0u};
  params.tileWorldSize = {tileWorldSize.x, tileWorldSize.y, 0.0f, 0.0f};
  params.worldOrigin = {worldOrigin.x, worldOrigin.y, 0.0f, 0.0f};
  m_paramsUbo->SetData(0, sizeof(params), &params);
}

} // namespace engine::render
