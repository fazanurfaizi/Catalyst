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
#include "engine/graphics/RenderPass.hpp"
#include "engine/graphics/Sampler.hpp"
#include "engine/graphics/ShaderStages.hpp"
#include "engine/math/Color.hpp"
#include "engine/math/Rect.hpp"
#include "engine/render/sprite/SpriteBatch.hpp"
#include "engine/render/sprite/SpriteDrawList.hpp"
#include "engine/render/texture/Texture.hpp"
#include "engine/resources/TextureAtlasAsset.hpp"
#include "engine/resources/builtin/BuiltinShaderQueries.hpp"
#include "engine/utils/Logger.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <memory>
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

Renderer::~Renderer() = default;

void Renderer::Init(graphics::Device &device, int width, int height) {
  if (width <= 0 || height <= 0) {
    Logger::Error("[Renderer::Init] invalid size %dx%d", width, height);
    return;
  }

  m_device = &device;
  m_width = width;
  m_height = height;

  graphics::BindGroupLayoutCreateInfo frameLayoutInfo;
  frameLayoutInfo.debugName = "FrameLayout";
  frameLayoutInfo.bindings.push_back(
      {0, graphics::BindingType::UniformBuffer,
       graphics::ShaderStageFlags::Vertex | graphics::ShaderStageFlags::Fragment, false});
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
      {2, graphics::BindingType::UniformBuffer, graphics::ShaderStageFlags::Fragment, false});
  m_compositeLayout = device.CreateBindGroupLayout(compositeLayoutInfo);

  graphics::BufferCreateInfo frameUboInfo;
  frameUboInfo.capacity = sizeof(glm::mat4);
  frameUboInfo.usage = graphics::BufferUsage::Uniform;
  frameUboInfo.debugName = "FrameUbo";
  m_frameUbo = device.CreateBuffer(frameUboInfo);

  graphics::BindGroupCreateInfo frameGroupInfo;
  frameGroupInfo.layout = m_frameLayout.get();
  frameGroupInfo.debugName = "FrameBindGroup";
  frameGroupInfo.entries.push_back({0, m_frameUbo.get(), 0, sizeof(glm::mat4), nullptr, nullptr});
  m_frameGroup = device.CreateBindGroup(frameGroupInfo);

  graphics::BufferCreateInfo compositeUboInfo;
  compositeUboInfo.capacity = sizeof(CompositeParamsGpu);
  compositeUboInfo.usage = graphics::BufferUsage::Uniform;
  compositeUboInfo.debugName = "CompositeParamsUbo";
  m_compositeParamsUbo = device.CreateBuffer(compositeUboInfo);

  // clang-format off
  constexpr float kFullscreenPositions[] = {
    -1.0f, -1.0f,
     1.0f, -1.0f,
     1.0f,  1.0f,
     1.0f,  1.0f,
    -1.0f,  1.0f,
    -1.0f, -1.0f,
  };
  // clang-format on

  graphics::BufferCreateInfo fullscreenInfo;
  fullscreenInfo.capacity = sizeof(kFullscreenPositions);
  fullscreenInfo.usage = graphics::BufferUsage::Vertex;
  fullscreenInfo.initData = kFullscreenPositions;
  fullscreenInfo.debugName = "FullscreenQuadVbo";
  m_fullscreenVbo = device.CreateBuffer(fullscreenInfo);

  // clang-format off
  constexpr float kCornerPositions[] = {
    -0.5f, -0.5f,
     0.5f, -0.5f,
     0.5f,  0.5f,
    -0.5f,  0.5f,
  };
  // clang-format on
  graphics::BufferCreateInfo cornerInfo;
  cornerInfo.capacity = sizeof(kCornerPositions);
  cornerInfo.usage = graphics::BufferUsage::Vertex;
  cornerInfo.initData = kCornerPositions;
  cornerInfo.debugName = "SpriteCornerVbo";
  m_spriteCornerVbo = device.CreateBuffer(cornerInfo);

  constexpr std::uint16_t kSpriteIndices[] = {0, 1, 2, 2, 3, 0};
  graphics::BufferCreateInfo indexInfo;
  indexInfo.capacity = sizeof(kSpriteIndices);
  indexInfo.usage = graphics::BufferUsage::Index;
  indexInfo.initData = kSpriteIndices;
  indexInfo.debugName = "SpriteIndicesIbo";
  m_spriteIndexIbo = device.CreateBuffer(indexInfo);

  m_spriteInstanceCapacity = kMaxSpriteInstances * kSpriteInstanceStride;
  graphics::BufferCreateInfo instanceInfo;
  instanceInfo.capacity = m_spriteInstanceCapacity;
  instanceInfo.usage = graphics::BufferUsage::Vertex;
  instanceInfo.debugName = "SpriteInstancesVbo";
  m_spriteInstanceVbo = device.CreateBuffer(instanceInfo);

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

  m_lightRenderer.Init(device);

  EnsureRenderTargets();
  SetTileCounts(width, height);
}

void Renderer::Resize(int width, int height) {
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
  RefreshShaders();
}

void Renderer::BeginFrame(const math::Camera &camera) {
  SyncReloadGeneration();

  if (m_frameActive) {
    Logger::Warn("[Renderer] BeginFrame while frame active");
    return;
  }

  EnsureRenderTargets();

  m_camera = camera;

  if (m_frameUbo) {
    m_frameUbo->SetData(0, sizeof(glm::mat4), &camera.viewProjection);
  }

  m_drawList.Clear();
  m_pipeline.Reset();
  m_hasSprites = false;
  m_hasLights = false;
  m_blitOverride = AttachNone;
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
    Logger::Warn("[Renderer] EndFrame with no submission");
    if (m_device && m_defaultPass) {
      auto &cmd = m_device->Cmd();
      cmd.BeginRenderPass(*m_defaultPass);
      cmd.EndRenderPass();
    }
  }

  m_drawList.Clear();
  m_lightBuffer.pointCount = 0;
  m_lightBuffer.directionalCount = 0;
  m_lightBuffer.spotCount = 0;
  m_hasSprites = false;
  m_hasLights = false;
  m_blitOverride = AttachNone;
  m_pipeline.Reset();
  m_frameActive = false;
}

void Renderer::Draw(const glm::vec2 &position, const glm::vec2 &scale, float rotation,
                    const math::Color color, const Texture *texture, const glm::vec2 &uvMin,
                    const glm::vec2 &uvMax, [[maybe_unused]] int layer) {
  m_drawList.Push(position, scale, rotation, color, texture, uvMin, uvMax);
  m_hasSprites = true;
}

const Texture *Renderer::GetTexture(const resources::TextureAsset &asset) {
  if (!m_device)
    return nullptr;

  SyncReloadGeneration();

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

void Renderer::ExecuteSprite() {
  if (!m_device || !m_spritePipeline || !m_frameGroup || !m_spriteCornerVbo || !m_spriteIndexIbo ||
      !m_spriteInstanceVbo)
    return;

  auto &cmd = m_device->Cmd();

  m_drawList.BuildBatches();
  const auto &groups = m_drawList.Groups();
  const auto &cmds = m_drawList.Commands();

  m_instanceScratch.resize(cmds.size());
  for (std::size_t i = 0; i < cmds.size(); ++i) {
    m_instanceScratch[i] = cmds[i].instance;
  }

  const std::size_t instanceBytes = m_instanceScratch.size() * sizeof(SpriteInstance);

  if (instanceBytes > m_spriteInstanceCapacity) {
    std::size_t newCapacity =
        std::max(m_spriteInstanceCapacity, kMaxSpriteInstances * kSpriteInstanceStride);
    while (newCapacity < instanceBytes) {
      newCapacity *= 2;
    }

    graphics::BufferCreateInfo info;
    info.capacity = newCapacity;
    info.usage = graphics::BufferUsage::Vertex;
    info.debugName = "SpriteInstancesVbo";
    m_spriteInstanceVbo = m_device->CreateBuffer(info);
    m_spriteInstanceCapacity = newCapacity;
  }

  if (instanceBytes > 0) {
    m_spriteInstanceVbo->SetData(0, instanceBytes, m_instanceScratch.data());
  }

  cmd.BeginRenderPass(m_sceneRT.Pass());
  cmd.SetPipeline(*m_spritePipeline);
  cmd.SetBindGroup(0, *m_frameGroup);
  cmd.SetVertexBuffer(0, *m_spriteCornerVbo);
  cmd.SetVertexBuffer(1, *m_spriteInstanceVbo);
  cmd.SetIndexBuffer(*m_spriteIndexIbo, graphics::IndexFormat::UInt16);

  m_lastDrawCalls = 0;
  m_lastQuadCount = static_cast<std::uint32_t>(cmds.size());

  for (const auto &group : groups) {
    const graphics::Texture *gpuTexture = nullptr;
    const graphics::Sampler *gpuSampler = nullptr;
    if (group.texture && group.texture->IsValid()) {
      gpuTexture = group.texture->GetTexture();
      gpuSampler = group.texture->GetSampler();
    } else if (m_defaultTexture && m_defaultTexture->IsValid()) {
      gpuTexture = m_defaultTexture->GetTexture();
      gpuSampler = m_defaultTexture->GetSampler();
    }
    if (!gpuTexture || !gpuSampler)
      continue;

    graphics::BindGroupCreateInfo groupInfo;
    groupInfo.layout = m_textureLayout.get();
    groupInfo.debugName = "SpriteTextureBindGroup";
    groupInfo.entries.push_back({0, nullptr, 0, 0, gpuTexture, gpuSampler});

    auto textureGroup = m_device->CreateBindGroup(groupInfo);
    cmd.SetBindGroup(1, *textureGroup);
    cmd.DrawIndexed(6, 0, 0, static_cast<std::uint32_t>(group.count),
                    static_cast<std::uint32_t>(group.start));
    ++m_lastDrawCalls;
  }

  cmd.EndRenderPass();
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
  cmd.SetPipeline(*m_lightPipeline);
  cmd.SetBindGroup(0, *group);
  cmd.SetVertexBuffer(0, *m_fullscreenVbo);
  cmd.Draw(6);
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

void Renderer::ExecuteFullscreen(int mode, const graphics::Texture *sceneTexture,
                                 const graphics::Texture *lightTexture) {
  if (!m_device || !m_compositePipeline || !m_defaultPass || !m_compositeParamsUbo ||
      !m_rtSampler || !sceneTexture || !lightTexture)
    return;

  CompositeParamsGpu params{};
  params.mode = mode;
  m_compositeParamsUbo->SetData(0, sizeof(params), &params);

  graphics::BindGroupCreateInfo groupInfo;
  groupInfo.layout = m_compositeLayout.get();
  groupInfo.debugName = "CompositeBindGroup";
  groupInfo.entries = {
      {0, nullptr, 0, 0, sceneTexture, m_rtSampler.get()},
      {1, nullptr, 0, 0, lightTexture, m_rtSampler.get()},
      {2, m_compositeParamsUbo.get(), 0, sizeof(CompositeParamsGpu), nullptr, nullptr},
  };
  auto group = m_device->CreateBindGroup(groupInfo);

  auto &cmd = m_device->Cmd();
  cmd.BeginRenderPass(*m_defaultPass);
  cmd.SetPipeline(*m_compositePipeline);
  cmd.SetBindGroup(0, *group);
  cmd.SetVertexBuffer(0, *m_fullscreenVbo);
  cmd.Draw(6);
  cmd.EndRenderPass();
}

void Renderer::EnsureRenderTargets() {
  if (!m_device)
    return;

  const bool targetsMatch = m_sceneRT.Width() == m_width && m_sceneRT.Height() == m_height &&
                            m_lightRT.Width() == m_width && m_lightRT.Height() == m_height;

  if (targetsMatch && m_defaultPass)
    return;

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
  if (m_assets && m_assets->GetReloadGeneration() != m_shaderGeneration)
    RefreshShaders();
}

void Renderer::RefreshShaders() {
  if (!m_assets)
    return;

  m_spritePipeline.reset();
  m_lightPipeline.reset();
  m_compositePipeline.reset();
  m_textureCache.clear();
  m_shaderStages.clear();
  m_shaderSources.clear();

  auto acquire = [&](std::string_view name) -> std::shared_ptr<resources::ShaderAsset> {
    return resources::builtin::AcquireShader(*m_assets, name);
  };

  m_spriteShader = acquire(asset::builtin::kSpriteShader);
  m_lightShader = acquire(asset::builtin::kLightShader);
  m_compositeShader = acquire(asset::builtin::kCompositeShader);

  m_shaderGeneration = m_assets->GetReloadGeneration();
  RebuildPipelines();
}

} // namespace engine::render
