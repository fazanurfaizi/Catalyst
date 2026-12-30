#pragma once

#include "engine/assets/manager/IAssetManager.hpp"
#include "engine/math/Camera.hpp"
#include "engine/math/Color.hpp"
#include "engine/render/ImGuiRenderer.hpp"
#include "engine/render/LightRenderer.hpp"
#include "engine/render/TextRenderer.hpp"
#include "engine/render/lighting/LightBuffer.hpp"
#include "engine/render/lighting/LightTileCuller.hpp"
#include "engine/render/pipeline/FullscreenQuad.hpp"
#include "engine/render/pipeline/RenderPipeline.hpp"
#include "engine/render/pipeline/RenderStage.hpp"
#include "engine/render/pipeline/RenderTarget.hpp"
#include "engine/render/sprite/SpriteDrawList.hpp"
#include "engine/render/texture/Texture.hpp"
#include "engine/resources/ShaderAsset.hpp"
#include "engine/resources/TextureAsset.hpp"
#include "engine/scene/Scene.hpp"

#include <cstdint>
#include <memory>
#include <unordered_map>

namespace engine::graphics {
class Device;
class BindGroup;
class BindGroupLayout;
class Buffer;
class Pipeline;
class Sampler;
class RenderPass;
class ShaderStages;
class Texture;
class RingBuffer;
} // namespace engine::graphics

namespace engine::render {

class SpriteBatch;

class Renderer {
public:
  explicit Renderer();
  ~Renderer();

  Renderer(const Renderer &) = delete;
  Renderer &operator=(const Renderer &) = delete;

  void Init(graphics::Device &device, int width, int height);
  void Resize(int width, int height);

  [[nodiscard]] float AspectRatio() const;
  [[nodiscard]] glm::mat4 UiProjection() const;
  [[nodiscard]] int Width() const { return m_width; }
  [[nodiscard]] int Height() const { return m_height; }

  void SetAssetManager(asset::IAssetManager *assets);

  void BeginFrame(const math::Camera &camera);
  void EndFrame();

  void RenderSprites(scene::Scene &scene, asset::IAssetManager *assets);
  // void RenderParticles(scene::Scene &scene, asset::IAssetManager *assets);
  void RenderLights(scene::Scene &scene);
  // void RenderCollision();
  // void RenderPhysics();
  // Builds/upload the ImGui font atlas. Call before the first ImGui::NewFrame().
  void UploadImGuiFontAtlas();
  void RenderImGui(const ImDrawData &data, int fbWidth, int fbHeight);

  void Draw(const glm::vec2 &position, const glm::vec2 &scale, float rotation,
            const math::Color color, const Texture *texture, const glm::vec2 &uvMin = {0, 0},
            const glm::vec2 &uvMax = {1, 1}, int layer = 0);

  const Texture *GetTexture(const resources::TextureAsset &asset);

  void DrawText(const resources::FontAsset &font, const std::string &text,
                const glm::vec2 &position, float scale, const math::Color &color,
                const glm::mat4 &projection, float maxWidth = 0.0f,
                TextAlignment alignment = TextAlignment::Left);

  [[nodiscard]] bool BeginStage(RenderStage s) { return m_pipeline.BeginStage(s); }
  void EndStage(RenderStage s) { m_pipeline.EndStage(s); }
  void BlitSource(Attachment src) { m_blitOverride = src; }

  void SetAmbientLight(const math::Color &color) { m_ambientColor = color; }
  LightBuffer &MutableLightBuffer() { return m_lightBuffer; }

  [[nodiscard]] std::uint32_t DrawCalls() const { return m_lastDrawCalls; }
  [[nodiscard]] std::uint32_t QuadCount() const { return m_lastQuadCount; }

private:
  struct TextureCacheEntry {};

  void EnsureRenderTargets();
  void UpdateTileGrid(const glm::mat4 &viewProjection);
  void BuildTileGrid();
  void SetTileCounts(int width, int height);
  void RebuildPipelines();

  void ExecuteSprite();
  void ExecuteLight();
  void ExecuteComposite();
  void ExecuteBlit(Attachment src);
  void ExecuteClearDepth();
  void ExecuteTextOverlay();
  void ExecuteFullscreen(int mode, const graphics::Texture *sceneTexture,
                         const graphics::Texture *lightTexture);

  void InvalidateCompositeGroups();
  graphics::BindGroup *GetOrCreateCompositeGroup(const graphics::Texture *sceneTexture,
                                                 const graphics::Texture *lightTexture);

  void RefreshShaders();
  void SyncReloadGeneration();
  graphics::ShaderStages *GetOrCreateShaderStages(const resources::ShaderAsset &asset);

  graphics::Device *m_device = nullptr;

  std::unique_ptr<graphics::BindGroupLayout> m_frameLayout;
  std::unique_ptr<graphics::BindGroupLayout> m_textureLayout;
  std::unique_ptr<graphics::BindGroupLayout> m_compositeLayout;

  std::unique_ptr<graphics::RingBuffer> m_frameRing;
  std::unique_ptr<graphics::RingBuffer> m_compositeParamsRing;
  std::unique_ptr<graphics::BindGroup> m_frameGroup;

  std::unique_ptr<graphics::Pipeline> m_spritePipeline;
  std::unique_ptr<graphics::Pipeline> m_lightPipeline;
  std::unique_ptr<graphics::Pipeline> m_compositePipeline;
  std::unique_ptr<graphics::Pipeline> m_textPipeline;
  std::unique_ptr<graphics::Pipeline> m_imguiPipeline;

  std::unique_ptr<graphics::Sampler> m_rtSampler;
  std::unique_ptr<graphics::RenderPass> m_defaultPass;
  std::unique_ptr<graphics::RenderPass> m_overlayPass;
  std::unique_ptr<Texture> m_defaultTexture;

  std::uint32_t m_frameOffset = 0;

  std::unordered_map<asset::AssetHandle, std::unique_ptr<graphics::ShaderStages>> m_shaderStages;
  std::unordered_map<asset::AssetHandle, std::shared_ptr<const asset::ShaderImportResult>>
      m_shaderSources;
  std::unordered_map<asset::AssetHandle, std::unique_ptr<Texture>> m_textureCache;

  std::shared_ptr<resources::ShaderAsset> m_spriteShader;
  std::shared_ptr<resources::ShaderAsset> m_lightShader;
  std::shared_ptr<resources::ShaderAsset> m_compositeShader;
  std::shared_ptr<resources::ShaderAsset> m_textShader;
  std::shared_ptr<resources::ShaderAsset> m_imguiShader;

  asset::IAssetManager *m_assets = nullptr;
  std::uint64_t m_shaderGeneration = 0;

  std::unique_ptr<SpriteBatch> m_batch;
  std::unique_ptr<TextRenderer> m_textRenderer;
  std::unique_ptr<ImGuiRenderer> m_imguiRenderer;

  SpriteDrawList m_drawList;
  RenderPipeline m_pipeline;

  RenderTarget m_sceneRT;
  RenderTarget m_lightRT;

  std::unique_ptr<graphics::BindGroup> m_compositeSceneLightGroup;
  std::unique_ptr<graphics::BindGroup> m_compositeLightSceneGroup;

  FullscreenQuad m_fullscreenQuad;

  LightRenderer m_lightRenderer;
  LightBuffer m_lightBuffer;
  LightTileCuller m_tileCuller;

  math::Camera m_camera;
  math::Color m_ambientColor = math::kColorWhite;

  int m_width = 0, m_height = 0;
  bool m_frameActive = false;
  bool m_hasSprites = false;
  bool m_hasLights = false;
  Attachment m_blitOverride = AttachNone;

  std::uint32_t m_lastDrawCalls = 0;
  std::uint32_t m_lastQuadCount = 0;
};

} // namespace engine::render
