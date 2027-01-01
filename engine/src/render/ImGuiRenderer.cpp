#include "engine/render/ImGuiRenderer.hpp"

#include "engine/graphics/BindGroup.hpp"
#include "engine/graphics/BindGroupLayout.hpp"
#include "engine/graphics/CommandList.hpp"
#include "engine/graphics/Device.hpp"
#include "engine/graphics/Enums.hpp"
#include "engine/graphics/Pipeline.hpp"
#include "engine/graphics/RingBuffer.hpp"
#include "engine/graphics/RingBufferRange.hpp"
#include "engine/graphics/Sampler.hpp"
#include "engine/graphics/Texture.hpp"
#include "engine/render/text/Font.hpp"
#include "engine/render/texture/Texture.hpp"
#include "engine/utils/Logger.hpp"

#include "glm/ext/matrix_clip_space.hpp"
#include "imgui.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <span>
#include <utility>
#include <vector>

namespace engine::render {

namespace {
[[nodiscard]] std::size_t AlignUp(std::size_t value, std::size_t alignment) {
  if (alignment <= 1) {
    return value;
  }
  return ((value + alignment - 1) / alignment) * alignment;
}

bool IsValidImGuiTexture(const render::Texture *texture) {
  return texture->IsValid() && texture->GetTexture() != nullptr && texture->GetSampler() != nullptr;
}
} // namespace

ImGuiRenderer::ImGuiRenderer() = default;

ImGuiRenderer::~ImGuiRenderer() { Release(); }

void ImGuiRenderer::Init(graphics::Device &device,
                         const graphics::BindGroupLayout &projectionLayout,
                         const graphics::BindGroupLayout &textureLayout) {
  Release();

  m_device = &device;
  m_projectionLayout = &projectionLayout;
  m_textureLayout = &textureLayout;

  const std::uint32_t framesInFlight = std::max<std::uint32_t>(1, device.FramesInFlight());
  const std::uint32_t alignment = std::max<std::uint32_t>(1, device.Info().uniformBufferAlignment);

  graphics::RingBufferCreateInfo ringInfo;
  ringInfo.size = framesInFlight * (sizeof(glm::mat4) + alignment);
  ringInfo.usage = graphics::BufferUsage::Uniform | graphics::BufferUsage::CpuWritable;
  ringInfo.debugName = "ImGuiProjectionRing";
  m_projectionRing = std::make_unique<graphics::RingBuffer>(device, ringInfo);

  graphics::BindGroupCreateInfo groupInfo;
  groupInfo.layout = m_projectionLayout;
  groupInfo.debugName = "ImGuiProjectionGroup";
  groupInfo.entries.push_back(
      {0, &m_projectionRing->GetBuffer(), 0, sizeof(glm::mat4), nullptr, nullptr});
  m_projectionGroup = device.CreateBindGroup(groupInfo);

  const std::size_t vertexBytes = kMaxVerticesPerFrame * sizeof(ImDrawVert);
  const std::size_t indexBytes = kMaxIndicesPerFrame * sizeof(ImDrawIdx);
  const std::size_t alignedVertexBytes = AlignUp(vertexBytes, alignment);
  const std::size_t alignedIndexBytes = AlignUp(indexBytes, alignment);
  const std::size_t perFrameBytes = alignedVertexBytes + alignedIndexBytes;

  graphics::RingBufferCreateInfo geometryInfo;
  geometryInfo.debugName = "ImGuiGeometryRing";
  geometryInfo.size = framesInFlight * (perFrameBytes + alignment);
  geometryInfo.usage = graphics::BufferUsage::Vertex | graphics::BufferUsage::Index |
                       graphics::BufferUsage::CpuWritable;
  m_geometryRing = std::make_unique<graphics::RingBuffer>(device, geometryInfo);
}

void ImGuiRenderer::UploadFontAtlas() {
  if (!m_device || !m_textureLayout) {
    Logger::Error("[render/ImGuiRenderer] UploadFontAtlas called before Init");
    return;
  }

  if (ImGui::GetCurrentContext() == nullptr) {
    Logger::Error("[render/ImGuiRenderer] ImGui context required before font atlas upload");
    return;
  }

  ImGuiIO &io = ImGui::GetIO();
  if (io.Fonts == nullptr) {
    Logger::Error("[render/ImGuiRenderer] ImGui IO fonts are unavailable");
    return;
  }

  if (io.Fonts->Locked) {
    Logger::Error("[render/ImGuiRenderer] rebuild must happen before ImGui::NewFrame()");
    return;
  }

  CollectRetired();
  m_fontAtlasDirty = true;

  unsigned char *pixels = nullptr;
  int width = 0;
  int height = 0;

  ImGui::GetIO().Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);
  if (pixels == nullptr || width <= 0 || height <= 0) {
    Logger::Error("[render/ImGuiRenderer] ImGui font atlas build failed");
    return;
  }

  auto texture = std::make_unique<Texture>();
  texture->Upload(*m_device, width, height, resources::ImageFormat::RGBA8, pixels,
                  /*generateMipmaps=*/false);
  if (!texture->IsValid()) {
    Logger::Error("[render/ImGuiRenderer] ImGui font atlas upload failed");
    return;
  }

  graphics::BindGroupCreateInfo groupInfo;
  groupInfo.debugName = "ImGuiFontGroup";
  groupInfo.layout = m_textureLayout;
  groupInfo.entries.push_back({0, nullptr, 0, 0, texture->GetTexture(), texture->GetSampler()});
  auto group = m_device->CreateBindGroup(groupInfo);
  if (!group) {
    Logger::Error("[render/ImGuiRenderer] ImGui font bind group creation failed");
    return;
  }

  // kepp old font until frames that referenced it are complete
  if (m_fontTextureId != 0) {
    auto oldIt = m_textures.find(m_fontTextureId);
    if (oldIt != m_textures.end()) {
      RetireEntry(std::move(oldIt->second));
      m_textures.erase(oldIt);
    }
  }

  const ImTextureID newFontId = AllocateTextureId();

  ImGuiTextureEntry entry;
  entry.texture = std::move(texture);
  entry.group = std::move(group);
  entry.ownedByRenderer = true;
  m_textures.emplace(newFontId, std::move(entry));

  m_fontTextureId = newFontId;
  m_fontAtlasDirty = false;

  io.Fonts->SetTexID(newFontId);
  io.BackendFlags |= ImGuiBackendFlags_RendererHasVtxOffset;
  io.Fonts->ClearTexData();
}

void ImGuiRenderer::EnsureFontAtlasReady() {
  CollectRetired();
  if (!IsFontAtlasReady())
    UploadFontAtlas();
}

ImTextureID ImGuiRenderer::RegisterTexture(const Texture *texture) {
  if (!m_device || !m_textureLayout || !IsValidImGuiTexture(texture))
    return 0;

  CollectRetired();

  graphics::BindGroupCreateInfo groupInfo;
  groupInfo.debugName = "ImGuiExternalTextureGroup";
  groupInfo.layout = m_textureLayout;
  groupInfo.entries.push_back({0, nullptr, 0, 0, texture->GetTexture(), texture->GetSampler()});
  auto group = m_device->CreateBindGroup(groupInfo);
  if (!group)
    return 0;

  const ImTextureID id = AllocateTextureId();
  ImGuiTextureEntry entry;
  entry.group = std::move(group);
  entry.ownedByRenderer = false;
  m_textures.emplace(id, std::move(entry));

  return id;
}

void ImGuiRenderer::UnregisterTexture(ImTextureID id) {
  if (id == 0 || id == m_fontTextureId)
    return;

  auto it = m_textures.find(id);
  if (it == m_textures.end())
    return;

  RetireEntry(std::move(it->second));
  m_textures.erase(it);
}

std::uint32_t ImGuiRenderer::AcquireProjectionOffset(const glm::mat4 &projection) {
  if (!m_device || !m_projectionRing) {
    Logger::Error("[render/ImGuiRenderer] ImGui projection ring is not initialized");
    std::abort();
  }
  const std::uint32_t alignment =
      std::max<std::uint32_t>(1, m_device->Info().uniformBufferAlignment);
  graphics::RingBufferRange range = m_projectionRing->Acquire(sizeof(glm::mat4), alignment);
  if (range.Span().size() < sizeof(glm::mat4)) {
    Logger::Error("[render/ImGuiRenderer] ImGui projection ring slice too small");
    std::abort();
  }

  std::memcpy(range.Span().data(), &projection, sizeof(glm::mat4));
  return static_cast<std::uint32_t>(range.Offset());
}

void ImGuiRenderer::Submit(graphics::CommandList &cmd, const graphics::Pipeline &pipeline,
                           const ImDrawData &drawData, int fbWidth, int fbHeight) {
  if (!m_device || !m_projectionGroup || !m_geometryRing)
    return;
  if (fbWidth <= 0 || fbHeight <= 0)
    return;
  if (!drawData.Valid || drawData.CmdListsCount <= 0)
    return;
  if (drawData.TotalVtxCount <= 0 || drawData.TotalIdxCount <= 0)
    return;

  if (m_textures.empty())
    UploadFontAtlas();

  CollectRetired();

  if (!IsFontAtlasReady()) {
    Logger::Error("[render/ImGuiRenderer] font atlas not ready; call "
                  "UploadFontAtlas() before ImGui::NewFrame()");
    return;
  }

  const float L = drawData.DisplayPos.x;
  const float R = drawData.DisplayPos.x + drawData.DisplaySize.x;
  const float B = drawData.DisplayPos.y + drawData.DisplaySize.y;
  const float T = drawData.DisplayPos.y;
  const glm::mat4 projection = glm::ortho(L, R, B, T, -1.0f, 1.0f);

  const std::uint32_t projectionOffset = AcquireProjectionOffset(projection);

  if (drawData.TotalVtxCount > kMaxVerticesPerFrame ||
      drawData.TotalIdxCount > kMaxIndicesPerFrame) {
    Logger::Error("[render/ImGuiRenderer] ImGui geometry budget exceeded: %dx%d",
                  drawData.TotalVtxCount, drawData.TotalIdxCount);
    std::abort();
  }

  const std::size_t vertexBytesNeeded = drawData.TotalVtxCount * sizeof(ImDrawVert);
  const std::size_t indexBytesNeeded = drawData.TotalIdxCount * sizeof(ImDrawIdx);
  const std::uint32_t alignment =
      std::max<std::uint32_t>(1, m_device->Info().uniformBufferAlignment);
  const std::size_t alignedVertexBytes = AlignUp(vertexBytesNeeded, alignment);
  const std::size_t sliceBytes = alignedVertexBytes + indexBytesNeeded;

  const graphics::RingBufferRange slice = m_geometryRing->Acquire(sliceBytes, alignment);
  if (slice.Span().size() < sliceBytes) {
    Logger::Error("[render/ImGuiRenderer] ImGui geometry ring slice overflow");
    std::abort();
  }

  const std::size_t sliceOffset = slice.Offset();
  std::byte *vertexDst = slice.Span().data();
  std::byte *indexDst = vertexDst + alignedVertexBytes;

  std::vector<std::uint32_t> listVertexBase(drawData.CmdListsCount);
  std::vector<std::uint32_t> listIndexBase(drawData.CmdListsCount);

  int runningVtx = 0;
  int runningIdx = 0;

  for (int i = 0; i < drawData.CmdListsCount; ++i) {
    ImDrawList *list = drawData.CmdLists[i];
    listVertexBase[i] = static_cast<std::uint32_t>(runningVtx);
    listIndexBase[i] = static_cast<std::uint32_t>(runningIdx);
    int vtxCount = list->VtxBuffer.Size;
    int idxCount = list->IdxBuffer.Size;
    std::memcpy(vertexDst + runningVtx * sizeof(ImDrawVert), list->VtxBuffer.Data,
                vtxCount * sizeof(ImDrawVert));
    std::memcpy(indexDst + runningIdx * sizeof(ImDrawIdx), list->IdxBuffer.Data,
                idxCount * sizeof(ImDrawIdx));
    runningVtx += vtxCount;
    runningIdx += idxCount;
  }

  auto indexFormat =
      (sizeof(ImDrawIdx) == 2) ? graphics::IndexFormat::UInt16 : graphics::IndexFormat::UInt32;

  cmd.SetPipeline(pipeline);
  cmd.SetBindGroup(0, *m_projectionGroup, std::span<const std::uint32_t>(&projectionOffset, 1));
  cmd.SetVertexBuffer(0, m_geometryRing->GetBuffer(), sliceOffset);
  cmd.SetIndexBuffer(m_geometryRing->GetBuffer(), indexFormat, sliceOffset + alignedVertexBytes);

  const ImVec2 clipOff = drawData.DisplayPos;
  const ImVec2 clipScale = drawData.FramebufferScale;

  const graphics::BindGroup *boundTextureGroup = nullptr;

  for (int i = 0; i < drawData.CmdListsCount; ++i) {
    ImDrawList *list = drawData.CmdLists[i];

    for (const ImDrawCmd &imCmd : list->CmdBuffer) {
      if (imCmd.UserCallback != nullptr) {
        imCmd.UserCallback(list, &imCmd);
        continue;
      }
      if (imCmd.ElemCount == 0) {
        continue;
      }

      auto textureIt = m_textures.find(imCmd.TextureId);
      if (textureIt == m_textures.end() || !textureIt->second.group) {
        Logger::Error("[render/ImGuiRenderer] unknown ImGui texture id %llu",
                      static_cast<unsigned long long>(imCmd.TextureId));
        continue;
      }

      const graphics::BindGroup *textureGroup = textureIt->second.group.get();
      if (textureGroup != boundTextureGroup) {
        cmd.SetBindGroup(1, *textureGroup);
        boundTextureGroup = textureGroup;
      }

      // ClipRect is in display coordinates. Translate by DisplayPos, clamp to the framebuffer,
      // scale to pixels, then flip Y for the GL/VK bottom-left scissor origin.
      float minX = (imCmd.ClipRect.x - clipOff.x) * clipScale.x;
      float minY = (imCmd.ClipRect.y - clipOff.y) * clipScale.y;
      float maxX = (imCmd.ClipRect.z - clipOff.x) * clipScale.x;
      float maxY = (imCmd.ClipRect.w - clipOff.y) * clipScale.y;

      minX = std::clamp(minX, 0.0f, static_cast<float>(fbWidth));
      maxX = std::clamp(maxX, 0.0f, static_cast<float>(fbWidth));
      minY = std::clamp(minY, 0.0f, static_cast<float>(fbHeight));
      maxY = std::clamp(maxY, 0.0f, static_cast<float>(fbHeight));

      if (maxX <= minX || maxY <= minY)
        continue;

      const int x = static_cast<int>(std::floor(minX));
      const int y = static_cast<int>(std::floor(minY));
      const int x1 = static_cast<int>(std::floor(maxX));
      const int y1 = static_cast<int>(std::floor(maxY));
      const int scissorW = x1 - x;
      const int scissorH = y1 - y;
      if (scissorW <= 0 || scissorH <= 0)
        continue;

      cmd.SetScissor(x, fbHeight - (y + scissorH), static_cast<std::uint32_t>(scissorW),
                     static_cast<std::uint32_t>(scissorH));

      std::uint32_t firstIndex = listIndexBase[i] + imCmd.IdxOffset;
      std::uint32_t baseVertex = listVertexBase[i] + imCmd.VtxOffset;
      cmd.DrawIndexed(imCmd.ElemCount, firstIndex, baseVertex);
    }
  }
}

void ImGuiRenderer::OnFrameCompleted(std::uint64_t frameIndex) {
  if (m_projectionRing)
    m_projectionRing->OnFrameCompleted(frameIndex);
  if (m_geometryRing)
    m_geometryRing->OnFrameCompleted(frameIndex);
}

void ImGuiRenderer::Release() {
  if (m_device)
    m_device->WaitIdle();

  m_textures.clear();
  m_retiredTextures.clear();

  m_projectionGroup.reset();
  m_projectionRing.reset();
  m_geometryRing.reset();

  m_fontTextureId = 0;
  m_nextTextureId = 1;
  m_fontAtlasDirty = true;

  m_device = nullptr;
  m_projectionLayout = nullptr;
  m_textureLayout = nullptr;
}

ImTextureID ImGuiRenderer::AllocateTextureId() noexcept {
  ImTextureID id = 0;
  do {
    id = m_nextTextureId++;
  } while (id == 0);
  return id;
}

bool ImGuiRenderer::IsFontAtlasReady() const {
  if (!m_device || m_fontAtlasDirty || m_fontTextureId == 0)
    return false;
  if (ImGui::GetCurrentContext() == nullptr)
    return false;

  ImGuiIO &io = ImGui::GetIO();
  if (io.Fonts == nullptr || !io.Fonts->TexReady)
    return false;
  if (io.Fonts->TexID != m_fontTextureId)
    return false;
  if (m_textures.find(m_fontTextureId) == m_textures.end())
    return false;

  return true;
}

void ImGuiRenderer::RetireEntry(ImGuiTextureEntry entry) {
  if (!entry.texture && !entry.group)
    return;
  if (!m_device) {
    m_retiredTextures.clear();
    return;
  }

  RetiredTextureEntry retired;
  retired.entry = std::move(entry);

  const std::uint64_t frame = m_device->FrameIndex();
  const std::uint64_t frames = std::max<std::uint32_t>(1, m_device->FramesInFlight() + 1);
  retired.retireAfterFrame = frame + frames;
  m_retiredTextures.push_back(std::move(retired));
}

void ImGuiRenderer::CollectRetired() {
  if (!m_device) {
    m_retiredTextures.clear();
    return;
  }

  const std::uint64_t frame = m_device->FrameIndex();
  std::erase_if(m_retiredTextures, [frame](const RetiredTextureEntry &retired) {
    return frame >= retired.retireAfterFrame;
  });
}

} // namespace engine::render
