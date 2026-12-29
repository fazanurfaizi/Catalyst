#include "engine/render/TextRenderer.hpp"

#include "engine/assets/core/AssetHandle.hpp"
#include "engine/assets/importer/font/FontImportResult.hpp"
#include "engine/graphics/BindGroup.hpp"
#include "engine/graphics/BindGroupLayout.hpp"
#include "engine/graphics/Buffer.hpp"
#include "engine/graphics/CommandList.hpp"
#include "engine/graphics/Device.hpp"
#include "engine/graphics/Enums.hpp"
#include "engine/graphics/Pipeline.hpp"
#include "engine/graphics/RingBuffer.hpp"
#include "engine/render/sprite/SpriteDrawList.hpp"
#include "engine/render/text/Font.hpp"
#include "engine/render/text/TextLayout.hpp"
#include "engine/resources/FontAsset.hpp"
#include "engine/resources/ShaderAsset.hpp"
#include "engine/utils/Logger.hpp"
#include "glm/ext/matrix_float4x4.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <glm/gtc/type_ptr.hpp>
#include <memory>
#include <span>
#include <utility>
#include <vector>

namespace engine::render {

namespace {

// clang-format off
constexpr float kCorners[] = {
    -0.5f, -0.5f,
     0.5f, -0.5f,
     0.5f,  0.5f,
    -0.5f,  0.5f,
};

constexpr std::uint16_t kIndices[] = {
    0, 1, 2, 2, 3, 0,
};
// clang-format on

Glyph ConvertGlyph(const asset::GlyphCpu &src) {
  Glyph g;

  const glm::vec2 &tl = src.texCoords[0];
  const glm::vec2 &br = src.texCoords[2];

  g.uvMin = {tl.x, tl.y};
  g.uvMax = {br.x, br.y};

  g.size = glm::ivec2(src.size);
  g.advance = src.advance;
  g.bearing = glm::ivec2(src.positions[0]);

  return g;
}

} // namespace

TextRenderer::FontCacheEntry::~FontCacheEntry() {
  atlasGroup.reset();
  gpu.reset();
}

TextRenderer::FontCacheEntry::FontCacheEntry(FontCacheEntry &&other) noexcept
    : cpu(std::move(other.cpu)), gpu(std::move(other.gpu)),
      atlasGroup(std::move(other.atlasGroup)) {}

TextRenderer::FontCacheEntry &
TextRenderer::FontCacheEntry::operator=(FontCacheEntry &&other) noexcept {
  if (this != &other) {
    atlasGroup.reset();
    gpu.reset();
    cpu = std::move(other.cpu);
    gpu = std::move(other.gpu);
    atlasGroup = std::move(other.atlasGroup);
  }
  return *this;
}

TextRenderer::TextRenderer() = default;

TextRenderer::~TextRenderer() { Release(); }

void TextRenderer::Init(graphics::Device &device, const graphics::BindGroupLayout &projectionLayout,
                        const graphics::BindGroupLayout &textureLayout, std::size_t maxGlypghs) {
  Release();

  if (maxGlypghs == 0) {
    Logger::Error("[Rende/TextRender] Init requires maxGlypghs > 0");
    std::abort();
  }

  m_device = &device;
  m_projectionLayout = &projectionLayout;
  m_textureLayout = &textureLayout;
  m_maxInstances = maxGlypghs;

  graphics::BufferCreateInfo cornerInfo;
  cornerInfo.capacity = sizeof(kCorners);
  cornerInfo.usage = graphics::BufferUsage::Vertex;
  cornerInfo.initData = kCorners;
  cornerInfo.debugName = "TextCornerVbo";
  m_cornerVbo = device.CreateBuffer(cornerInfo);

  graphics::BufferCreateInfo indexInfo;
  indexInfo.capacity = sizeof(kIndices);
  indexInfo.usage = graphics::BufferUsage::Index;
  indexInfo.initData = kIndices;
  indexInfo.debugName = "TextIndicesIbo";
  m_indexIbo = device.CreateBuffer(indexInfo);

  const std::size_t framesInFlight = std::max<std::size_t>(1, device.FramesInFlight());
  const std::size_t alignment = std::max<std::size_t>(1, device.Info().uniformBufferAlignment);

  {
    const std::size_t maxBytes = m_maxInstances * sizeof(SpriteInstance);
    graphics::RingBufferCreateInfo ringInfo;
    ringInfo.size = framesInFlight * (maxBytes + alignment);
    ringInfo.usage = graphics::BufferUsage::Vertex | graphics::BufferUsage::CpuWritable;
    ringInfo.debugName = "TextInstanceRing";
    m_instanceRing = std::make_unique<graphics::RingBuffer>(device, ringInfo);
  }

  {
    const std::size_t sliceStride = ((sizeof(glm::mat4) + alignment - 1) / alignment) * alignment;
    graphics::RingBufferCreateInfo ringInfo;
    ringInfo.size = framesInFlight * (kMaxProjectionSlices * sliceStride + alignment);
    ringInfo.usage = graphics::BufferUsage::Uniform | graphics::BufferUsage::CpuWritable;
    ringInfo.debugName = "TextProjectionRing";
    m_projectionRing = std::make_unique<graphics::RingBuffer>(device, ringInfo);

    graphics::BindGroupCreateInfo groupInfo;
    groupInfo.layout = m_projectionLayout;
    groupInfo.debugName = "TextProjectionBindGroup";
    groupInfo.entries.push_back(
        {0, &m_projectionRing->GetBuffer(), 0, sizeof(glm::mat4), nullptr, nullptr});
    m_projectionGroup = device.CreateBindGroup(groupInfo);
  }
}

void TextRenderer::Release() {
  m_groups.clear();
  m_scratchInstances.clear();

  m_retiredGroups.clear();

  for (auto &[handle, entry] : m_fontCache) {
    static_cast<void>(handle);
    entry.atlasGroup.reset();
    entry.gpu.reset();
    entry.cpu.reset();
  }
  m_fontCache.clear();

  for (auto &retired : m_retiredFonts) {
    retired.entry.atlasGroup.reset();
    retired.entry.gpu.reset();
  }
  m_retiredFonts.clear();

  m_projectionGroup.reset();
  m_projectionRing.reset();
  m_instanceRing.reset();
  m_indexIbo.reset();
  m_cornerVbo.reset();

  m_device = nullptr;
  m_projectionLayout = nullptr;
  m_textureLayout = nullptr;

  m_instanceSpan = {};
  m_sliceOffset = 0;
  m_maxInstances = 0;
  m_instanceCount = 0;
  m_lastProjection = glm::mat4{1.0f};
  m_currentProjectionOffset = 0;
  m_projectionSliceCount = 0;
  m_hasProjection = false;
  m_lastDrawCalls = 0;
  m_lastInstanceCount = 0;
}

void TextRenderer::BeginFrame() {
  m_groups.clear();
  m_scratchInstances.clear();
  m_instanceCount = 0;
  m_instanceSpan = {};
  m_sliceOffset = 0;
  m_lastDrawCalls = 0;
  m_lastInstanceCount = 0;
  m_hasProjection = false;
  m_currentProjectionOffset = 0;
  m_projectionSliceCount = 0;

  if (!m_device || !m_instanceRing || m_maxInstances == 0)
    return;

  const std::size_t maxBytes = m_maxInstances * sizeof(SpriteInstance);
  const std::size_t alignment = std::max<std::size_t>(1, m_device->Info().uniformBufferAlignment);
  auto frameRange = m_instanceRing->Acquire(maxBytes, alignment);
  m_instanceSpan = frameRange.Span();
  if (m_instanceSpan.size() < maxBytes) {
    Logger::Error("[Render/TextRenderer] instance ring slice is %zu bytes, need %zu",
                  m_instanceSpan.size(), maxBytes);
    std::abort();
  }
  m_sliceOffset = static_cast<std::uint32_t>(frameRange.Offset());
}

TextRenderer::FontCacheEntry *TextRenderer::GetOrUploadFont(const resources::FontAsset &fontAsset) {
  if (!m_device || !fontAsset.cpu) {
    return nullptr;
  }

  const asset::AssetHandle handle = fontAsset.Handle();
  auto it = m_fontCache.find(handle);
  if (it != m_fontCache.end() && it->second.cpu == fontAsset.cpu && it->second.gpu) {
    return &it->second;
  }

  const asset::FontImportResult &cpu = *fontAsset.cpu;
  const std::size_t expected =
      static_cast<std::size_t>(cpu.atlasWidth) * static_cast<std::size_t>(cpu.atlasHeight);
  if (cpu.atlasPixels.size() != expected) {
    Logger::Error("[Render/TextRenderer] font atlas pixel buffer size mismatch: "
                  "have %zu, expected %zu",
                  cpu.atlasPixels.size(), expected);
    return nullptr;
  }

  auto font = std::make_unique<Font>();
  if (!font->UploadAtlasFromR8(*m_device, cpu.atlasWidth, cpu.atlasHeight,
                               cpu.atlasPixels.data())) {
    Logger::Error("[Render/TextRenderer] font atlas upload failed");
    return nullptr;
  }

  for (std::size_t i = 0; i < cpu.glyphs.size(); ++i) {
    font->SetGlyph(cpu.firstCodepoint + static_cast<std::uint32_t>(i), ConvertGlyph(cpu.glyphs[i]));
  }
  font->SetMetrics(cpu.ascent, cpu.descent, cpu.lineGap);

  if (it != m_fontCache.end()) {
    RetireActiveFont(it->second);
    m_fontCache.erase(it);
  }

  FontCacheEntry entry;
  entry.cpu = fontAsset.cpu;
  entry.gpu = std::move(font);
  auto [insertedIt, inserted] = m_fontCache.emplace(handle, std::move(entry));
  if (!inserted) {
    Logger::Error("[Render/TextRenderer] failed to insert font cache entry");
    return nullptr;
  }
  return &insertedIt->second;
}

graphics::BindGroup *TextRenderer::GetOrCreateAtlasGroup(FontCacheEntry &entry) {
  if (entry.atlasGroup)
    return entry.atlasGroup.get();
  if (!m_device || !m_textureLayout || !entry.gpu)
    return nullptr;

  const Texture &atlas = entry.gpu->GetAtlas();
  if (!atlas.IsValid() || atlas.GetTexture() == nullptr || atlas.GetSampler() == nullptr) {
    return nullptr;
  }

  graphics::BindGroupCreateInfo groupInfo;
  groupInfo.layout = m_textureLayout;
  groupInfo.debugName = "TexAtlasBindGroup";
  groupInfo.entries.push_back({0, nullptr, 0, 0, atlas.GetTexture(), atlas.GetSampler()});
  entry.atlasGroup = m_device->CreateBindGroup(groupInfo);
  return entry.atlasGroup.get();
}

std::uint32_t TextRenderer::AcquireProjectionOffset(const glm::mat4 &projection) {
  if (m_hasProjection && std::memcmp(&m_lastProjection, &projection, sizeof(glm::mat4)) == 0) {
    return m_currentProjectionOffset;
  }

  if (!m_device || !m_projectionRing) {
    Logger::Error("[Render/TextRenderer] projection ring is not initialized");
    std::abort();
  }
  if (m_projectionSliceCount >= kMaxProjectionSlices) {
    Logger::Error("[Render/TextRenderer] projection ring capacity exceeded: max %u "
                  "distinct projections per frame",
                  kMaxProjectionSlices);
    std::abort();
  }

  const std::size_t alignment = std::max<std::size_t>(1, m_device->Info().uniformBufferAlignment);
  auto range = m_projectionRing->Acquire(sizeof(glm::mat4), alignment);
  if (range.Span().size() < sizeof(glm::mat4)) {
    Logger::Error("[Render/TextRenderer] projection ring slice is too small");
    std::abort();
  }

  std::memcpy(range.Span().data(), &projection, sizeof(glm::mat4));

  m_lastProjection = projection;
  m_currentProjectionOffset = static_cast<std::uint32_t>(range.Offset());
  m_hasProjection = true;
  ++m_projectionSliceCount;
  return m_currentProjectionOffset;
}

void TextRenderer::Draw(const resources::FontAsset &font, const std::string &text,
                        const glm::vec2 &position, float scale, const math::Color &color,
                        const glm::mat4 &projection, float maxWidth, TextAlignment alignment) {
  if (text.empty()) {
    return;
  }

  if (!m_device || m_instanceSpan.data() == nullptr || m_maxInstances == 0) {
    Logger::Error("[Render/TextRenderer] Draw called before Init/BeginFrame");
    return;
  }

  FontCacheEntry *entry = GetOrUploadFont(font);
  if (entry == nullptr) {
    Logger::Warn("[Render/TextRenderer] font unavailable, skipping draw");
    return;
  }

  graphics::BindGroup *atlasGroup = GetOrCreateAtlasGroup(*entry);
  if (atlasGroup == nullptr) {
    Logger::Warn("[Render/TextRenderer] font atlas bind group unavailable");
    return;
  }

  m_scratchInstances.clear();
  TextLayout::BuildTextBatch(*entry->gpu, text, maxWidth, scale, alignment, color,
                             m_scratchInstances, position);
  if (m_scratchInstances.empty()) {
    return;
  }

  const std::size_t count = m_scratchInstances.size();
  if (count > m_maxInstances - m_instanceCount) {
    Logger::Error("[Render/TextRender] glyph instance capacity exceedede: have %u, "
                  "requested %zu, max %zu",
                  static_cast<unsigned>(m_instanceCount), count, m_maxInstances);
    std::abort();
  }

  const std::uint32_t projectionOffset = AcquireProjectionOffset(projection);
  const std::size_t byteOffset = static_cast<std::size_t>(m_instanceCount) * sizeof(SpriteInstance);
  std::memcpy(m_instanceSpan.data() + byteOffset, m_scratchInstances.data(),
              count * sizeof(SpriteInstance));

  const std::uint32_t firstInstance = m_instanceCount;
  m_instanceCount += static_cast<std::uint32_t>(count);

  if (!m_groups.empty()) {
    Group &last = m_groups.back();
    if (last.atlasGroup == atlasGroup && last.projectionOffset == projectionOffset) {
      last.count += static_cast<std::uint32_t>(count);
      return;
    }
  }

  m_groups.push_back(
      {firstInstance, static_cast<std::uint32_t>(count), atlasGroup, projectionOffset});
}

void TextRenderer::Submit(graphics::CommandList &cmd, const graphics::Pipeline &pipeline) {
  m_lastDrawCalls = 0;
  m_lastInstanceCount = m_instanceCount;

  if (!m_device || !m_instanceRing || !m_cornerVbo || !m_indexIbo || !m_projectionGroup ||
      m_groups.empty()) {
    return;
  }

  cmd.SetPipeline(pipeline);
  cmd.SetVertexBuffer(0, *m_cornerVbo);
  cmd.SetVertexBuffer(1, m_instanceRing->GetBuffer(), m_sliceOffset);
  cmd.SetIndexBuffer(*m_indexIbo, graphics::IndexFormat::UInt16);

  bool hasProjection = false;
  std::uint32_t boundProjection = 0;
  const graphics::BindGroup *boundAtlas = nullptr;

  for (const auto &group : m_groups) {
    if (group.atlasGroup == nullptr)
      continue;

    if (!hasProjection || group.projectionOffset != boundProjection) {
      boundProjection = group.projectionOffset;
      hasProjection = true;
      cmd.SetBindGroup(0, *m_projectionGroup, std::span<const std::uint32_t>(&boundProjection, 1));
    }

    if (group.atlasGroup != boundAtlas) {
      boundAtlas = group.atlasGroup;
      cmd.SetBindGroup(1, *group.atlasGroup);
    }

    cmd.DrawIndexed(6, 0, 0, group.count, group.firstInstance);
    ++m_lastDrawCalls;
  }
}

void TextRenderer::InvalidateFontGroups() {
  const std::uint32_t delay = DeferredFrames();
  for (auto &[handle, entry] : m_fontCache) {
    static_cast<void>(handle);
    if (!entry.atlasGroup)
      continue;

    RetireGroup retired;
    retired.group = std::move(entry.atlasGroup);
    retired.framesRemaining = delay;
    m_retiredGroups.push_back(std::move(retired));
  }
}

void TextRenderer::OnFrameCompleted(std::uint64_t frameIndex) {
  if (m_instanceRing)
    m_instanceRing->OnFrameCompleted(frameIndex);
  if (m_projectionRing)
    m_projectionRing->OnFrameCompleted(frameIndex);

  m_groups.clear();
  m_instanceCount = 0;
  m_instanceSpan = {};
  m_sliceOffset = 0;

  for (auto &retired : m_retiredGroups) {
    if (retired.framesRemaining > 0)
      --retired.framesRemaining;
  }

  std::erase_if(m_retiredGroups,
                [](const RetireGroup &retired) { return retired.framesRemaining == 0; });

  for (auto &retired : m_retiredFonts) {
    if (retired.framesRemaining > 0)
      --retired.framesRemaining;
  }

  std::erase_if(m_retiredFonts,
                [](const RetiredFontEntry &retired) { return retired.framesRemaining == 0; });
}

std::uint32_t TextRenderer::DeferredFrames() const noexcept {
  if (!m_device)
    return 1;
  return std::max<std::uint32_t>(1, m_device->FramesInFlight()) + 1;
}

void TextRenderer::RetireActiveFont(FontCacheEntry &entry) {
  if (!entry.cpu && !entry.gpu && !entry.atlasGroup) {
    return;
  }

  RetiredFontEntry retired;
  retired.entry = std::move(entry);
  retired.framesRemaining = DeferredFrames();
  m_retiredFonts.push_back(std::move(retired));
}

} // namespace engine::render
