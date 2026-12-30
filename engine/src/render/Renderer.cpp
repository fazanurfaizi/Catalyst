#include "engine/render/Renderer.hpp"

#include "engine/assets/builtin/BuiltinShaders.hpp"
#include "engine/assets/core/AssetHandle.hpp"
#include "engine/components/Light.hpp"
#include "engine/components/Sprite.hpp"
#include "engine/components/Transform.hpp"
#include "engine/graphics/BindGroup.hpp"
#include "engine/graphics/BindGroupLayout.hpp"
#include "engine/graphics/Buffer.hpp"
#include "engine/graphics/CommandList.hpp"
#include "engine/graphics/Device.hpp"
#include "engine/graphics/Enums.hpp"
#include "engine/graphics/Pipeline.hpp"
#include "engine/graphics/PipelineState.hpp"
#include "engine/graphics/RenderPass.hpp"
#include "engine/graphics/RingBuffer.hpp"
#include "engine/graphics/Sampler.hpp"
#include "engine/graphics/ShaderStages.hpp"
#include "engine/math/Color.hpp"
#include "engine/math/Rect.hpp"
#include "engine/render/TextRenderer.hpp"
#include "engine/render/sprite/SpriteBatch.hpp"
#include "engine/render/sprite/SpriteDrawList.hpp"
#include "engine/render/texture/Texture.hpp"
#include "engine/resources/TextureAtlasAsset.hpp"
#include "engine/resources/builtin/BuiltinShaderQueries.hpp"
#include "engine/utils/Logger.hpp"

#include "imgui.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <memory>
#include <stdalign.h>
#include <utility>
#include <vector>

namespace engine::render {

namespace {

struct alignas(16) CompositeParamsGpu {
  int mode;
  int padding[3];
};
static_assert(sizeof(CompositeParamsGpu) == 16,
              "CompositeParamsGpu must match the std140 CompositeParams block");

constexpr std::size_t kMaxSpriteInstances = 4096;
constexpr std::size_t kSpriteInstanceStride = sizeof(SpriteInstance);

} // namespace

Renderer::Renderer() = default;

Renderer::~Renderer() { Release(); };

void Renderer::Init(graphics::Device &device, int width, int height) {
  if (width <= 0 || height <= 0) {
    Logger::Error("[Renderer::Init] invalid size %dx%d", width, height);
    return;
  }

  Release();

  m_device = &device;
  m_width = width;
  m_height = height;
  m_frameActive = false;
  m_hasSprites = false;
  m_hasLights = false;
  m_blitOverride = AttachNone;

  graphics::BindGroupLayoutCreateInfo frameLayoutInfo;
  frameLayoutInfo.debugName = "FrameLayout";
  frameLayoutInfo.bindings.push_back(
      {0, graphics::BindingType::UniformBuffer,
       graphics::ShaderStageFlags::Vertex | graphics::ShaderStageFlags::Fragment, true});
  m_frameLayout = device.CreateBindGroupLayout(frameLayoutInfo);

  graphics::BindGroupLayoutCreateInfo textureLayoutInfo;
  textureLayoutInfo.debugName = "TextureLayout";
  textureLayoutInfo.bindings.push_back(
      {0, graphics::BindingType::SampledImage, graphics::ShaderStageFlags::Fragment, false});
  m_textureLayout = device.CreateBindGroupLayout(textureLayoutInfo);

  graphics::BindGroupLayoutCreateInfo compositeLayoutInfo;
  compositeLayoutInfo.debugName = "CompositeLayout";
  compositeLayoutInfo.bindings.push_back(
      {0, graphics::BindingType::SampledImage, graphics::ShaderStageFlags::Fragment, false});
  compositeLayoutInfo.bindings.push_back(
      {1, graphics::BindingType::SampledImage, graphics::ShaderStageFlags::Fragment, false});
  compositeLayoutInfo.bindings.push_back(
      {2, graphics::BindingType::UniformBuffer, graphics::ShaderStageFlags::Fragment, true});
  m_compositeLayout = device.CreateBindGroupLayout(compositeLayoutInfo);

  const std::size_t uboAlign = std::max<std::size_t>(1, device.Info().uniformBufferAlignment);
  const std::size_t framesInFlight = std::max<std::size_t>(1, device.FramesInFlight());

  {
    graphics::RingBufferCreateInfo ringInfo;
    ringInfo.size = framesInFlight * (sizeof(glm::mat4) + uboAlign);
    ringInfo.debugName = "FrameUboRing";
    m_frameRing = std::make_unique<graphics::RingBuffer>(device, ringInfo);

    graphics::BindGroupCreateInfo frameGroupInfo;
    frameGroupInfo.layout = m_frameLayout.get();
    frameGroupInfo.debugName = "FrameBindGroup";
    frameGroupInfo.entries.push_back(
        {0, &m_frameRing->GetBuffer(), 0, sizeof(glm::mat4), nullptr, nullptr});
    m_frameGroup = device.CreateBindGroup(frameGroupInfo);
  }

  {
    graphics::RingBufferCreateInfo ringInfo;
    ringInfo.size = framesInFlight * (sizeof(CompositeParamsGpu) + uboAlign);
    ringInfo.debugName = "CompositeParamRing";
    m_compositeParamsRing = std::make_unique<graphics::RingBuffer>(device, ringInfo);
  }

  graphics::SamplerCreateInfo samplerInfo;
  samplerInfo.minFilter = graphics::Filter::Linear;
  samplerInfo.magFilter = graphics::Filter::Linear;
  samplerInfo.mipmapMode = graphics::Filter::Linear;
  samplerInfo.wrapU = graphics::AddressMode::ClampToEdge;
  samplerInfo.wrapV = graphics::AddressMode::ClampToEdge;
  samplerInfo.debugName = "RenderTargetSampler";
  m_rtSampler = device.CreateSampler(samplerInfo);

  m_defaultTexture = std::make_unique<Texture>();
  m_defaultTexture->CreateSolid(*m_device, 0xFFFFFFFF);

  m_batch = std::make_unique<SpriteBatch>();
  m_batch->Init(device, *m_textureLayout, m_defaultTexture.get());

  m_textRenderer = std::make_unique<TextRenderer>();
  m_textRenderer->Init(device, *m_frameLayout, *m_textureLayout);

  m_imguiRenderer = std::make_unique<ImGuiRenderer>();
  m_imguiRenderer->Init(device, *m_frameLayout, *m_textureLayout);

  m_fullscreenQuad.Init(device);

  m_lightRenderer.Init(device);

  EnsureRenderTargets();
  SetTileCounts(width, height);
}

void Renderer::Resize(int width, int height) {
  if (width <= 0 || height <= 0) {
    Logger::Warn("[render/Renderer] Resize ignored invalid size %dx%d", width, height);
    return;
  }

  if (width == m_width && height == m_height)
    return;

  m_width = width;
  m_height = height;
  EnsureRenderTargets();
  SetTileCounts(width, height);
}

float Renderer::AspectRatio() const {
  return m_height > 0 ? static_cast<float>(m_width) / static_cast<float>(m_height) : 1.0f;
}

glm::mat4 Renderer::UiProjection() const {
  return glm::ortho(0.0f, static_cast<float>(m_width), static_cast<float>(m_height), 0.0f, -1.0f,
                    1.0f);
}

void Renderer::SetAssetManager(asset::IAssetManager *assets) {
  m_assets = assets;

  if (m_frameActive) {
    m_shaderGeneration = std::numeric_limits<std::uint64_t>::max();
    return;
  }

  if (m_device)
    m_device->WaitIdle();

  RefreshShaders();
}

void Renderer::BeginFrame(const math::Camera &camera) {
  if (m_frameActive) {
    Logger::Warn("[Renderer] BeginFrame while frame active");
    return;
  }

  SyncReloadGeneration();

  EnsureRenderTargets();

  m_camera = camera;

  if (m_frameRing && m_device) {
    const std::size_t alignment = std::max<std::size_t>(1, m_device->Info().uniformBufferAlignment);
    auto range = m_frameRing->Acquire(sizeof(glm::mat4), alignment);
    std::memcpy(range.Span().data(), &camera.viewProjection, sizeof(glm::mat4));
    m_frameOffset = static_cast<std::uint32_t>(range.Offset());
  } else {
    m_frameOffset = 0;
  }

  if (m_batch)
    m_batch->Begin(camera.viewProjection);

  if (m_textRenderer)
    m_textRenderer->BeginFrame();

  m_drawList.Clear();
  m_pipeline.Reset();
  m_hasSprites = false;
  m_hasLights = false;
  m_blitOverride = AttachNone;
  m_lastDrawCalls = 0;
  m_lastQuadCount = 0;
  m_frameActive = true;
}

void Renderer::EndFrame() {
  if (!m_frameActive) {
    Logger::Warn("[Renderer] EndFrame without Begin");
    return;
  }

  const bool wantComposite = m_hasSprites && m_hasLights;
  const bool wantSpriteOnly = m_hasSprites && !m_hasLights;
  const bool wantLightOnly = !m_hasSprites && m_hasLights;
  const bool hasText = m_textRenderer && m_textRenderer->HasPending();

  if (wantLightOnly) {
    if (m_pipeline.BeginStage(RenderStage::ClearDepth)) {
      ExecuteClearDepth();
      m_pipeline.EndStage(RenderStage::ClearDepth);
    }
  }

  if (m_hasSprites) {
    if (m_pipeline.BeginStage(RenderStage::Sprite)) {
      ExecuteSprite();
      m_pipeline.EndStage(RenderStage::Sprite);
    }
  }

  if (m_hasLights) {
    if (m_pipeline.BeginStage(RenderStage::Light)) {
      ExecuteLight();
      m_pipeline.EndStage(RenderStage::Light);
    }
  }

  if (m_blitOverride != AttachNone) {
    if (m_pipeline.BeginStage(RenderStage::Blit)) {
      ExecuteBlit(m_blitOverride);
      m_pipeline.EndStage(RenderStage::Blit);
    }
  } else if (wantComposite) {
    if (m_pipeline.BeginStage(RenderStage::Composite)) {
      ExecuteComposite();
      m_pipeline.EndStage(RenderStage::Composite);
    }
  } else if (wantSpriteOnly) {
    if (m_pipeline.BeginStage(RenderStage::Blit)) {
      ExecuteBlit(AttachSceneColor);
      m_pipeline.EndStage(RenderStage::Blit);
    }
  } else if (wantLightOnly) {
    if (m_pipeline.BeginStage(RenderStage::Blit)) {
      ExecuteBlit(AttachLightColor);
      m_pipeline.EndStage(RenderStage::Blit);
    }
  } else {
    if (!hasText)
      Logger::Warn("[Renderer] EndFrame with no submission");

    if (m_device && m_defaultPass) {
      auto &cmd = m_device->Cmd();
      cmd.BeginRenderPass(*m_defaultPass);
      cmd.EndRenderPass();
    }
  }

  if (hasText)
    ExecuteTextOverlay();

  m_drawList.Clear();
  m_lightBuffer.pointCount = 0;
  m_lightBuffer.directionalCount = 0;
  m_lightBuffer.spotCount = 0;
  m_hasSprites = false;
  m_hasLights = false;
  m_blitOverride = AttachNone;
  m_pipeline.Reset();
  m_frameActive = false;

  if (m_device) {
    const std::uint64_t frame = m_device->FrameIndex();
    if (m_frameRing)
      m_frameRing->OnFrameCompleted(frame);
    if (m_compositeParamsRing)
      m_compositeParamsRing->OnFrameCompleted(frame);
    if (m_batch)
      m_batch->OnFrameCompleted(frame);
    if (m_textRenderer)
      m_textRenderer->OnFrameCompleted(frame);
    m_lightRenderer.OnFrameCompleted(frame);
  }
}

void Renderer::Draw(const glm::vec2 &position, const glm::vec2 &scale, float rotation,
                    const math::Color color, const Texture *texture, const glm::vec2 &uvMin,
                    const glm::vec2 &uvMax, [[maybe_unused]] int layer) {
  m_drawList.Push(position, scale, rotation, color, texture, uvMin, uvMax);
  m_hasSprites = true;
}

void Renderer::DrawText(const resources::FontAsset &font, const std::string &text,
                        const glm::vec2 &position, float scale, const math::Color &color,
                        const glm::mat4 &projection, float maxWidth, TextAlignment alignment) {
  if (!m_frameActive || !m_textRenderer)
    return;
  m_textRenderer->Draw(font, text, position, scale, color, projection, maxWidth, alignment);
}

const Texture *Renderer::GetTexture(const resources::TextureAsset &asset) {
  if (!m_device)
    return nullptr;

  const asset::AssetHandle handle = asset.Handle();
  if (auto it = m_textureCache.find(handle); it != m_textureCache.end())
    return it->second.get();

  const auto &spec = asset.GetSpecification();
  const auto &pixels = asset.CpuPixels();
  if (spec.width == 0 || spec.height == 0 || pixels.empty()) {
    Logger::Error("[Renderer] texture %s has no CPU pixel data", handle.ToString().c_str());
    return nullptr;
  }

  auto texture = std::make_unique<Texture>();
  texture->Upload(*m_device, static_cast<int>(spec.width), static_cast<int>(spec.height),
                  spec.format, pixels.data());
  if (!texture->IsValid()) {
    Logger::Error("[Renderer] texture upload failed for %s", handle.ToString().c_str());
    return nullptr;
  }

  auto [it, inserted] = m_textureCache.emplace(handle, std::move(texture));
  return it->second.get();
}

void Renderer::RenderSprites(scene::Scene &scene, asset::IAssetManager *assets) {
  auto &reg = scene.Registry();

  struct Cmd {
    const components::Transform *t;
    const components::Sprite *s;
    float yKey;
  };
  std::vector<Cmd> cmds;

  for (auto [e, s, t] : reg.View<components::Sprite, components::Transform>()) {
    const float hx = t.scale.x * 0.5f;
    const float hy = t.scale.y * 0.5f;
    float ex = hx;
    float ey = hy;

    if (t.rotation != 0.0f) {
      const float c = std::cos(t.rotation);
      const float sn = std::sin(t.rotation);
      ex = std::abs(hx * c) + std::abs(hy * sn);
      ey = std::abs(hx * sn) + std::abs(hy * c);
    }

    math::Rect eRect(t.position.x - ex, t.position.y - ey, ex * 2.0f, ey * 2.0f);

    if (!m_camera.visibleBounds.Intersects(eRect))
      continue;

    const float key = (s.ySortKey != 0.0f) ? s.ySortKey : t.position.y;
    cmds.push_back({&t, &s, key});
  }

  std::sort(cmds.begin(), cmds.end(), [](const Cmd &a, const Cmd &b) {
    if (a.s->layer != b.s->layer)
      return static_cast<int>(a.s->layer) < static_cast<int>(b.s->layer);
    return a.yKey < b.yKey;
  });

  std::unordered_map<asset::AssetHandle, std::shared_ptr<resources::TextureAtlasAsset>> atlasCache;

  auto resolveAtlas = [&](asset::AssetHandle h) -> std::shared_ptr<resources::TextureAtlasAsset> {
    if (h.IsNull())
      return nullptr;
    auto it = atlasCache.find(h);
    if (it != atlasCache.end())
      return it->second;
    auto a = assets ? assets->Acquire<resources::TextureAtlasAsset>(h) : nullptr;
    atlasCache[h] = a;
    return a;
  };

  for (const auto &c : cmds) {
    const components::Sprite &s = *c.s;
    if (s.atlas.IsNull() || s.regionName.empty()) {
      Draw(c.t->position, c.t->scale, c.t->rotation, s.color, nullptr, {0.0f, 0.0f}, {0.0f, 0.0f},
           static_cast<int>(s.layer));
      continue;
    }

    auto atlas = resolveAtlas(s.atlas);
    if (!atlas)
      continue;

    const auto *region = atlas->GetRegion(s.regionName);
    if (!region)
      continue;

    const Texture *texture = GetTexture(*atlas);
    if (!texture) {
      Logger::Warn("[Renderer] atlas upload failed for handle %s", s.atlas.ToString().c_str());
      continue;
    }

    Draw(c.t->position, c.t->scale, c.t->rotation, c.s->color, texture, region->uvMin,
         region->uvMax, static_cast<int>(c.s->layer));
  }
}

void Renderer::RenderLights(scene::Scene &scene) {
  auto &reg = scene.Registry();

  m_lightBuffer.pointCount = 0;
  m_lightBuffer.directionalCount = 0;
  m_lightBuffer.spotCount = 0;

  for (auto [e, t, l] : reg.View<components::Transform, components::PointLight>()) {
    if (m_lightBuffer.pointCount >= LightBuffer::kMaxPoint)
      break;

    auto &g = m_lightBuffer.points[m_lightBuffer.pointCount++];
    g.position = glm::vec4(t.position.x, t.position.y, 0.0f, 1.0f);
    g.ambient = glm::vec4(l.ambient, 0.0f);
    g.diffuse = glm::vec4(l.diffuse, 0.0f);
    g.specular = glm::vec4(l.specular, 0.0f);
    g.attenuation = glm::vec4(l.constant, l.linear, l.quadratic, 0.0f);
  }

  for (auto [e, l] : reg.View<components::DirectionalLight>()) {
    if (m_lightBuffer.directionalCount >= LightBuffer::kMaxDirectional)
      break;

    auto &g = m_lightBuffer.directional[m_lightBuffer.directionalCount++];
    g.direction = glm::vec4(math::safeNormalize(l.direction, {0.0f, -1.0f, 0.0f}), 0.0f);
    g.color = math::Color::fromVec4(l.color.toVec4() * l.intensity).withAlpha(1.0f);
  }

  for (auto [e, t, l] : reg.View<components::Transform, components::SpotLight>()) {
    if (m_lightBuffer.spotCount >= LightBuffer::kMaxSpot)
      break;

    auto &g = m_lightBuffer.spots[m_lightBuffer.spotCount++];
    g.position = glm::vec4(t.position.x, t.position.y, 0.0f, 0.0f);
    g.direction = glm::vec4(math::safeNormalize(l.direction, {0.0f, -1.0f, 0.0f}), 0.0f);
    g.color = math::Color::fromVec4(l.color.toVec4() * l.intensity).withAlpha(1.0f);
    g.cone = glm::vec4(l.viewAngle, l.fadeAngle, 0.0f, 0.0f);

    const float r = (l.radius > 0.001f) ? l.radius : 15.0f;
    g.attenuation = glm::vec4(1.0f, 4.5f / r, 75.0f / (r * r), 0.0f);
  }

  m_hasLights = (m_lightBuffer.pointCount > 0 || m_lightBuffer.directionalCount > 0 ||
                 m_lightBuffer.spotCount > 0);
}

void Renderer::UploadImGuiFontAtlas() {
  if (!m_imguiRenderer)
    return;
  m_imguiRenderer->UploadFontAtlas();
}

void Renderer::RenderImGui(const ImDrawData &data, int fbWidth, int fbHeight) {
  if (!m_device || !m_imguiRenderer || !m_imguiPipeline || !m_overlayPass)
    return;

  auto &cmd = m_device->Cmd();
  cmd.BeginRenderPass(*m_overlayPass);
  m_imguiRenderer->Submit(cmd, *m_imguiPipeline, data, fbWidth, fbHeight);
  cmd.EndRenderPass();
}

void Renderer::ExecuteSprite() {
  if (!m_device || !m_spritePipeline || !m_frameGroup || !m_batch)
    return;

  m_drawList.BuildBatches();
  const auto &groups = m_drawList.Groups();
  const auto &instances = m_drawList.Instances();

  for (const auto &group : groups) {
    if (group.start >= instances.size()) {
      continue;
    }
    const std::size_t count = std::min(group.count, instances.size() - group.start);
    if (count == 0) {
      continue;
    }
    m_batch->DrawInstances(instances.data() + group.start, count, group.texture);
  }

  auto &cmd = m_device->Cmd();
  cmd.BeginRenderPass(m_sceneRT.Pass());
  m_batch->Submit(cmd, *m_spritePipeline, *m_frameGroup, m_frameOffset);
  cmd.EndRenderPass();

  m_lastDrawCalls = m_batch->LastDrawCalls();
  m_lastQuadCount = static_cast<std::size_t>(m_drawList.Size());
}

void Renderer::ExecuteLight() {
  if (!m_device || !m_lightPipeline)
    return;

  UpdateTileGrid(m_camera.viewProjection);
  BuildTileGrid();

  m_lightRenderer.Upload(m_lightBuffer);
  m_lightRenderer.UploadParams(
      glm::inverse(m_camera.viewProjection), m_ambientColor, m_lightBuffer.pointCount,
      m_lightBuffer.directionalCount, m_lightBuffer.spotCount, m_tileCuller.TilesX(),
      m_tileCuller.TilesY(), {m_tileCuller.TileWorldW(), m_tileCuller.TileWorldH()},
      m_tileCuller.WorldOrigin());

  auto *group = m_lightRenderer.Group();
  if (!group)
    return;

  auto &cmd = m_device->Cmd();
  cmd.BeginRenderPass(m_lightRT.Pass());
  m_fullscreenQuad.Submit(cmd, *m_lightPipeline, *group, m_lightRenderer.DynamicOffsets());
  cmd.EndRenderPass();
}

void Renderer::ExecuteComposite() { ExecuteFullscreen(0, m_sceneRT.Color(), m_lightRT.Color()); }

void Renderer::ExecuteBlit(Attachment src) {
  if (src == AttachLightColor) {
    ExecuteFullscreen(2, m_lightRT.Color(), m_sceneRT.Color());
  } else {
    ExecuteFullscreen(1, m_sceneRT.Color(), m_lightRT.Color());
  }
}

void Renderer::ExecuteClearDepth() {
  if (!m_device)
    return;
  auto &cmd = m_device->Cmd();
  cmd.BeginRenderPass(m_sceneRT.Pass());
  cmd.EndRenderPass();
}

void Renderer::ExecuteTextOverlay() {
  if (!m_device || !m_textRenderer || !m_textPipeline || !m_overlayPass ||
      !m_textRenderer->HasPending()) {
    return;
  }

  auto &cmd = m_device->Cmd();
  cmd.BeginRenderPass(*m_overlayPass);
  m_textRenderer->Submit(cmd, *m_textPipeline);
  cmd.EndRenderPass();

  m_lastDrawCalls += m_textRenderer->LastDrawCalls();
  m_lastQuadCount += m_textRenderer->LastInstanceCount();
}

void Renderer::ExecuteFullscreen(int mode, const graphics::Texture *sceneTexture,
                                 const graphics::Texture *lightTexture) {
  if (!m_device || !m_compositeLayout || !m_compositePipeline || !m_defaultPass ||
      !m_compositeParamsRing || !m_rtSampler || !sceneTexture || !lightTexture ||
      !m_fullscreenQuad.IsValid())
    return;

  auto paramsRange = m_compositeParamsRing->Acquire(sizeof(CompositeParamsGpu), 16);
  CompositeParamsGpu params{};
  params.mode = mode;
  std::memcpy(paramsRange.Span().data(), &params, sizeof(params));

  graphics::BindGroup *group = GetOrCreateCompositeGroup(sceneTexture, lightTexture);
  if (!group)
    return;

  auto &cmd = m_device->Cmd();
  cmd.BeginRenderPass(*m_defaultPass);
  const std::uint32_t offset = static_cast<std::uint32_t>(paramsRange.Offset());
  m_fullscreenQuad.Submit(cmd, *m_compositePipeline, *group,
                          std::span<const std::uint32_t>(&offset, 1));
  cmd.EndRenderPass();
}

void Renderer::InvalidateCompositeGroups() {
  m_compositeSceneLightGroup.reset();
  m_compositeLightSceneGroup.reset();
}

void Renderer::Release() {
  if (m_textRenderer) {
    m_textRenderer->Release();
    m_textRenderer.reset();
  }

  if (m_imguiRenderer) {
    m_imguiRenderer->Release();
    m_imguiRenderer.reset();
  }

  if (m_batch) {
    m_batch->InvalidateTextureGroups();
    m_batch.reset();
  }

  InvalidateCompositeGroups();

  m_fullscreenQuad.Release();
  m_frameGroup.reset();
  m_defaultPass.reset();
  m_overlayPass.reset();

  m_defaultTexture.reset();
  m_textureCache.clear();
  m_shaderStages.clear();
  m_shaderSources.clear();

  m_spritePipeline.reset();
  m_lightPipeline.reset();
  m_compositePipeline.reset();
  m_textPipeline.reset();
  m_imguiPipeline.reset();

  m_lightRenderer.Release();
  m_lightBuffer = {};
  m_frameRing.reset();
  m_compositeParamsRing.reset();
  m_rtSampler.reset();
  m_frameLayout.reset();
  m_textureLayout.reset();
  m_compositeLayout.reset();
  m_device = nullptr;
}

void Renderer::EnsureRenderTargets() {
  if (!m_device)
    return;

  const bool targetsMatch = m_sceneRT.Width() == m_width && m_sceneRT.Height() == m_height &&
                            m_lightRT.Width() == m_width && m_lightRT.Height() == m_height;

  if (targetsMatch && m_defaultPass && m_overlayPass)
    return;

  InvalidateCompositeGroups();

  m_sceneRT.Create(*m_device, m_width, m_height);
  m_lightRT.Create(*m_device, m_width, m_height);

  graphics::RenderPassDescription passInfo;
  passInfo.width = m_width;
  passInfo.height = m_height;
  passInfo.debugName = "DefaultFramebufferPass";

  graphics::ColorAttachment color;
  color.texture = nullptr;
  color.load = graphics::LoadAction::Clear;
  color.store = graphics::StoreAction::Store;
  color.clearValue = math::Color{0.15f, 0.20f, 0.30f, 1.0f};

  passInfo.colors.push_back(color);
  passInfo.depth.load = graphics::LoadAction::DontCare;
  passInfo.depth.store = graphics::StoreAction::DontCare;

  m_defaultPass = m_device->CreateRenderPass(passInfo);

  graphics::RenderPassDescription overlayInfo;
  overlayInfo.width = m_width;
  overlayInfo.height = m_height;
  overlayInfo.debugName = "TextOverlayPass";

  graphics::ColorAttachment overlayColor;
  overlayColor.texture = nullptr;
  overlayColor.load = graphics::LoadAction::Load;
  overlayColor.store = graphics::StoreAction::Store;

  overlayInfo.colors.push_back(overlayColor);
  overlayInfo.depth.load = graphics::LoadAction::DontCare;
  overlayInfo.depth.store = graphics::StoreAction::DontCare;

  m_overlayPass = m_device->CreateRenderPass(overlayInfo);

  RebuildPipelines();
}

void Renderer::UpdateTileGrid(const glm::mat4 &viewProjection) {
  const glm::mat4 invVP = glm::inverse(viewProjection);

  auto unproject = [&invVP](float x, float y) {
    glm::vec4 p = invVP * glm::vec4(x, y, 0.0f, 1.0f);
    const float invW = (std::abs(p.w) > 1e-6f) ? 1.0f / p.w : 1.0f;
    return glm::vec2(p.x * invW, p.y * invW);
  };

  const glm::vec2 c0 = unproject(-1.0f, -1.0f);
  const glm::vec2 c1 = unproject(1.0f, -1.0f);
  const glm::vec2 c2 = unproject(1.0f, 1.0f);
  const glm::vec2 c3 = unproject(-1.0f, 1.0f);

  const glm::vec2 lo = glm::min(glm::min(c0, c1), glm::min(c2, c3));
  const glm::vec2 hi = glm::max(glm::max(c0, c1), glm::max(c2, c3));

  // Guard against a degenerate/identity projection.
  const float sceneW = std::max(hi.x - lo.x, 1e-3f);
  const float sceneH = std::max(hi.y - lo.y, 1e-3f);

  const auto tilesX = m_tileCuller.TilesX();
  const auto tilesY = m_tileCuller.TilesY();

  m_tileCuller.SetTileGrid(tilesX, tilesY, sceneW / static_cast<float>(tilesX),
                           sceneH / static_cast<float>(tilesY), lo);
}

void Renderer::BuildTileGrid() {
  m_tileCuller.Build(m_lightBuffer.points, m_lightBuffer.pointCount);
  m_lightRenderer.UploadTileGrid(m_tileCuller.Offsets().data(), m_tileCuller.Offsets().size(),
                                 m_tileCuller.Indices().data(), m_tileCuller.Indices().size());
}

void Renderer::SetTileCounts(int width, int height) {
  if (width <= 0 || height <= 0)
    return;

  constexpr std::uint32_t kTilePx = LightTileCuller::kTileSizePx;
  const std::uint32_t tx = std::max(1u, static_cast<std::uint32_t>(width) / kTilePx);
  const std::uint32_t ty = std::max(1u, static_cast<std::uint32_t>(height) / kTilePx);
  m_tileCuller.SetTileGrid(tx, ty, 1.0f, 1.0f, {0.0f, 0.0f}); // size overwritten below
}

void Renderer::RebuildPipelines() {
  if (!m_device)
    return;

  m_spritePipeline.reset();
  m_compositePipeline.reset();
  m_lightPipeline.reset();
  m_textPipeline.reset();
  m_imguiPipeline.reset();

  graphics::Device &device = *m_device;

  auto buildSpritePipeline = [&](graphics::ShaderStages &stages) {
    graphics::PipelineCreateInfo info;
    info.name = "SpritePipeline";
    info.shaderStages = &stages;
    info.bindGroupLayouts = {m_frameLayout.get(), m_textureLayout.get()};

    info.vertexInput.strides = {static_cast<std::uint32_t>(2 * sizeof(float)),
                                static_cast<std::uint32_t>(sizeof(SpriteInstance))};

    info.vertexInput.attributes = {
        {0, 0, graphics::VertexFormat::Float2, 0, 0},
        {1, 1, graphics::VertexFormat::Float2,
         static_cast<std::uint32_t>(offsetof(SpriteInstance, position)), 1},
        {2, 1, graphics::VertexFormat::Float2,
         static_cast<std::uint32_t>(offsetof(SpriteInstance, scale)), 1},
        {3, 1, graphics::VertexFormat::Float,
         static_cast<std::uint32_t>(offsetof(SpriteInstance, rotation)), 1},
        {4, 1, graphics::VertexFormat::Float4,
         static_cast<std::uint32_t>(offsetof(SpriteInstance, color)), 1},
        {5, 1, graphics::VertexFormat::Float4,
         static_cast<std::uint32_t>(offsetof(SpriteInstance, uvRect)), 1},
    };

    info.inputAssembly.topology = graphics::PrimitiveTopology::TriangleList;
    info.colorBlend = graphics::ColorBlendState::AlphaBlend();
    info.depthStencil = graphics::DepthStencilState::TestDisabled();
    info.colorAttachmentFormats = {graphics::Format::RGBA16_Float};
    info.depthAttachmentFormat = graphics::Format::D24_Unorm_S8_Uint;
    info.sampleCount = 1;

    m_spritePipeline = device.CreatePipeline(info);
  };

  if (m_spriteShader) {
    if (auto *stages = GetOrCreateShaderStages(*m_spriteShader)) {
      buildSpritePipeline(*stages);
    }
  }

  if (m_lightShader && m_lightRenderer.Layout()) {
    if (auto *stages = GetOrCreateShaderStages(*m_lightShader)) {
      graphics::PipelineCreateInfo info;
      info.name = "LightPipeline";
      info.shaderStages = stages;
      info.bindGroupLayouts = {m_lightRenderer.Layout()};
      info.vertexInput.strides = {static_cast<std::uint32_t>(2 * sizeof(float))};
      info.vertexInput.attributes = {{0, 0, graphics::VertexFormat::Float2, 0, 0}};
      info.inputAssembly.topology = graphics::PrimitiveTopology::TriangleList;
      info.colorBlend = graphics::ColorBlendState::Disabled();
      info.depthStencil = graphics::DepthStencilState::TestDisabled();
      info.colorAttachmentFormats = {graphics::Format::RGBA16_Float};
      info.depthAttachmentFormat = graphics::Format::D24_Unorm_S8_Uint;
      info.sampleCount = 1;
      m_lightPipeline = device.CreatePipeline(info);
    }
  }

  if (m_compositeShader) {
    if (auto *stages = GetOrCreateShaderStages(*m_compositeShader)) {
      graphics::PipelineCreateInfo info;
      info.name = "CompositePipeline";
      info.shaderStages = stages;
      info.bindGroupLayouts = {m_compositeLayout.get()};
      info.vertexInput.strides = {static_cast<std::uint32_t>(2 * sizeof(float))};
      info.vertexInput.attributes = {
          {0, 0, graphics::VertexFormat::Float2, 0, 0},
      };
      info.inputAssembly.topology = graphics::PrimitiveTopology::TriangleList;
      info.colorBlend = graphics::ColorBlendState::Disabled();
      info.depthStencil = graphics::DepthStencilState::TestDisabled();
      info.colorAttachmentFormats = {graphics::Format::RGBA8_Unorm};
      info.depthAttachmentFormat = graphics::Format::Undefined;
      info.sampleCount = 1;
      m_compositePipeline = device.CreatePipeline(info);
    }
  }

  if (m_textShader) {
    if (auto *stages = GetOrCreateShaderStages(*m_textShader)) {
      graphics::PipelineCreateInfo info;
      info.name = "TextPipeline";
      info.shaderStages = stages;
      info.bindGroupLayouts = {m_frameLayout.get(), m_textureLayout.get()};
      info.vertexInput.strides = {static_cast<std::uint32_t>(2 * sizeof(float)),
                                  static_cast<std::uint32_t>(sizeof(SpriteInstance))};
      info.vertexInput.attributes = {
          {0, 0, graphics::VertexFormat::Float2, 0, 0},
          {1, 1, graphics::VertexFormat::Float2,
           static_cast<std::uint32_t>(offsetof(SpriteInstance, position)), 1},
          {2, 1, graphics::VertexFormat::Float2,
           static_cast<std::uint32_t>(offsetof(SpriteInstance, scale)), 1},
          {3, 1, graphics::VertexFormat::Float,
           static_cast<std::uint32_t>(offsetof(SpriteInstance, rotation)), 1},
          {4, 1, graphics::VertexFormat::Float4,
           static_cast<std::uint32_t>(offsetof(SpriteInstance, color)), 1},
          {5, 1, graphics::VertexFormat::Float4,
           static_cast<std::uint32_t>(offsetof(SpriteInstance, uvRect)), 1},
      };
      info.inputAssembly.topology = graphics::PrimitiveTopology::TriangleList;
      info.colorBlend = graphics::ColorBlendState::AlphaBlend();
      info.depthStencil = graphics::DepthStencilState::TestDisabled();
      info.depthStencil.depthWrite = false;
      info.colorAttachmentFormats = {graphics::Format::RGBA8_Unorm};
      info.depthAttachmentFormat = graphics::Format::Undefined;
      info.sampleCount = 1;
      m_textPipeline = device.CreatePipeline(info);
    }
  }

  if (m_imguiShader) {
    if (auto *stages = GetOrCreateShaderStages(*m_imguiShader)) {
      graphics::PipelineCreateInfo info;
      info.name = "ImGuiPipeline";
      info.shaderStages = stages;
      info.bindGroupLayouts = {m_frameLayout.get(), m_textureLayout.get()};
      info.vertexInput.strides = {sizeof(ImDrawVert)};
      info.vertexInput.attributes = {
          {0, 0, graphics::VertexFormat::Float2,
           static_cast<std::uint32_t>(offsetof(ImDrawVert, pos)), 0},
          {1, 0, graphics::VertexFormat::Float2,
           static_cast<std::uint32_t>(offsetof(ImDrawVert, uv)), 0},
          {2, 0, graphics::VertexFormat::UByte4_Unorm,
           static_cast<std::uint32_t>(offsetof(ImDrawVert, col)), 0},
      };
      info.inputAssembly.topology = graphics::PrimitiveTopology::TriangleList;
      info.colorBlend = graphics::ColorBlendState::AlphaBlend();
      info.depthStencil = graphics::DepthStencilState::TestDisabled();
      info.rasterization.scissorTest = true;
      info.colorAttachmentFormats = {graphics::Format::RGBA8_Unorm};
      info.depthAttachmentFormat = graphics::Format::Undefined;
      m_imguiPipeline = device.CreatePipeline(info);
    }
  }
}

graphics::ShaderStages *Renderer::GetOrCreateShaderStages(const resources::ShaderAsset &asset) {
  if (!m_device || !asset.cpu)
    return nullptr;

  const asset::AssetHandle handle = asset.Handle();
  auto sourceIt = m_shaderSources.find(handle);
  auto stageIt = m_shaderStages.find(handle);
  if (sourceIt != m_shaderSources.end() && sourceIt->second == asset.cpu &&
      stageIt != m_shaderStages.end()) {
    return stageIt->second.get();
  }

  graphics::ShaderStagesCreateInfo info;
  info.name = asset.cpu->debugName;
  info.stages = {
      {graphics::ShaderStage::Vertex, "", asset.cpu->vertexSource, "main"},
      {graphics::ShaderStage::Fragment, "", asset.cpu->fragmentSource, "main"},
  };

  auto stages = m_device->CreateShaderStages(info);
  if (!stages) {
    Logger::Error("[Renderer] shader stage creation failed for %s", asset.cpu->debugName.c_str());
    m_shaderSources.erase(handle);
    m_shaderStages.erase(handle);
    return nullptr;
  }

  m_shaderSources[handle] = asset.cpu;
  graphics::ShaderStages *raw = stages.get();
  m_shaderStages[handle] = std::move(stages);
  return raw;
}

void Renderer::SyncReloadGeneration() {
  if (!m_assets || m_frameActive)
    return;

  const std::uint64_t gen = m_assets->GetReloadGeneration();
  if (gen == m_shaderGeneration)
    return;

  if (m_device)
    m_device->WaitIdle();

  RefreshShaders();
  m_shaderGeneration = gen;
}

graphics::BindGroup *Renderer::GetOrCreateCompositeGroup(const graphics::Texture *sceneTexture,
                                                         const graphics::Texture *lightTexture) {
  if (!m_device || !m_compositeLayout || !m_rtSampler || !m_compositeParamsRing)
    return nullptr;

  std::unique_ptr<graphics::BindGroup> *slot = nullptr;
  if (sceneTexture == m_sceneRT.Color() && lightTexture == m_lightRT.Color()) {
    slot = &m_compositeSceneLightGroup;
  } else if (sceneTexture == m_lightRT.Color() && m_lightRT.Color()) {
    slot = &m_compositeLightSceneGroup;
  } else {
    Logger::Warn("[Render/Renderer] unexpected composite texture pair");
    return nullptr;
  }

  if (*slot) {
    return slot->get();
  }

  graphics::BindGroupCreateInfo groupInfo;
  groupInfo.layout = m_compositeLayout.get();
  groupInfo.debugName = "CompositeBindGroup";
  groupInfo.entries = {
      {0, nullptr, 0, 0, sceneTexture, m_rtSampler.get()},
      {1, nullptr, 0, 0, lightTexture, m_rtSampler.get()},
      {2, &m_compositeParamsRing->GetBuffer(), 0, sizeof(CompositeParamsGpu), nullptr, nullptr},
  };
  *slot = m_device->CreateBindGroup(groupInfo);
  return slot->get();
}

void Renderer::RefreshShaders() {
  if (!m_assets)
    return;

  if (m_frameActive) {
    Logger::Error("[render/Renderer] RefreshShaders called during active frame");
    return;
  }

  if (m_device)
    m_device->WaitIdle();

  if (m_batch)
    m_batch->InvalidateTextureGroups();

  if (m_textRenderer)
    m_textRenderer->InvalidateFontGroups();

  InvalidateCompositeGroups();

  m_spritePipeline.reset();
  m_lightPipeline.reset();
  m_compositePipeline.reset();
  m_textPipeline.reset();
  m_imguiPipeline.reset();
  m_textureCache.clear();
  m_shaderStages.clear();
  m_shaderSources.clear();

  auto acquire = [&](std::string_view name) -> std::shared_ptr<resources::ShaderAsset> {
    return resources::builtin::AcquireShader(*m_assets, name);
  };

  m_spriteShader = acquire(asset::builtin::kSpriteShader);
  m_lightShader = acquire(asset::builtin::kLightShader);
  m_compositeShader = acquire(asset::builtin::kCompositeShader);
  m_textShader = acquire(asset::builtin::kTextShader);
  m_imguiShader = acquire(asset::builtin::kImGuiShader);

  m_shaderGeneration = m_assets->GetReloadGeneration();
  RebuildPipelines();
}

} // namespace engine::render
