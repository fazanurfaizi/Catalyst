# Assets -> Resources -> Graphics/Render pipeline

This document explains how catalyst turns a file on disk (or an embedded
built-in) into pixels, audio, or animation data, and where every piece of state
lives. It is the ownership and data-flow companion to the RHI documents:

- [rhi-overview.md](./rhi-overview.md) - what the RHI is and how a frame records
- [rhi-objects.md](./rhi-objects.md) - responsibilities of each RHI object
- [rhi-implementation.md](./rhi-implementation.md) - historical build plan
  (note: those older docs use the historical `engine/rhi` paths; the live
  namespaces are `engine::graphics` and `engine::render`)

The single rule behind the whole pipeline:

> **Assets and resources are CPU-only. GPU objects live in the render layer and
> are created through `engine::graphics::Device`.**

`engine_assets` and `engine_resources` never include a graphics header. A
resource asset never owns a texture, shader program, font atlas texture, or
`Device` pointer. If a consumer needs the GPU form of an asset, it asks the
render layer to upload/cache it.

---

## 1. Layer map and dependency direction

```text
+----------------------------------------------------------------------------+
| game / ECS systems / states                                                |
|   PlayingState, TextRenderSystem, AudioSystem, AnimationSystem, ...        |
+------------------------------------+---------------------------------------+
                                     | Acquire<T>(handle), GetTexture(asset),
                                     | TextRenderer::Draw, Renderer::Draw
                                     v
+----------------------------------------------------------------------------+
| engine_render   (engine/src/render, engine/include/engine/render)          |
|   Renderer, TextRenderer, render::Texture, render::Font                    |
|   owns GPU caches and render targets; calls graphics::Device               |
+------------------+--------------------------------+------------------------+
                   | uses                           | uses
                   v                                v
+----------------------------------+   +-------------------------------------+
| engine_resources                 |   | engine_graphics                     |
|   Texture2DAsset, TextureAtlas,  |   |   Device, Texture, Sampler,         |
|   FontAsset, ShaderAsset,        |   |   ShaderStages, Pipeline,           |
|   SoundAsset, AnimationAsset     |   |   BindGroup, RenderPass, ...        |
|   finalizers: ImportResult ->    |   |   (backend-neutral RHI contract,    |
|   typed CPU Asset                |   |   OpenGL backend)                   |
+------------------+---------------+   +------------------+------------------+
                   | uses                               | uses
                   v                                    v
+----------------------------------------------------------------------------+
| engine_assets   (engine/src/assets, engine/include/engine/assets)          |
|   AssetRecord, ImporterRegistry, IAssetImporter, ImportResult,            |
|   ImportedAssetData, FinalizerRegistry, AssetManagerRuntime/Editor        |
|   importers: PNG/JPG, atlas, TTF, GLSL, audio metadata, JSON animation    |
+------------------------------------+---------------------------------------+
                                     | uses
                                     v
+----------------------------------------------------------------------------+
| engine_utils, engine_math, engine_animation (data types), engine_core     |
+----------------------------------------------------------------------------+
```

Actual CMake boundaries:

- `engine_assets` links `engine_utils`, `engine_math`, `engine_animation`,
  `nlohmann_json` and privately `glm`, `stb_image`, `miniaudio`. It does **not**
  link graphics.
- `engine_resources` links only `engine_utils`, `engine_math`, `engine_assets`.
  It does **not** link `engine_graphics`, `glad`, or `stb`.
- `engine_render` links `engine_assets`, `engine_resources`, `engine_components`,
  `engine_scene`, `engine_math`, `engine_utils`, `engine_core` and privately
  `glm`, `glad`, `glfw`.
- `engine_graphics` is the RHI implementation. Only the render layer and the
  game bootstrap (`Game`) should touch it directly.

Dependency direction is strictly downward:

```text
game/ECS --> render --> graphics
                |
                +--> resources --> assets --> utils/math/animation
```

Nothing in `assets` or `resources` knows that `render` or `graphics` exists.

---

## 2. Two phases: CPU data vs GPU object

Every asset type follows the same two-stage shape:

```text
stage 1: CPU-only (safe for background loading, no GPU, no Device)
  file on disk / embedded builtin
      |
      v
  IAssetImporter::Import(ImportRequest)
      |
      v
  ImportResult<ImportedAssetDataPtr>   (plain CPU structs: pixels, glyphs,
      |                                 shader text, file path, tracks, ...)
      v
  FinalizerRegistry::Finalize(handle, data)
      |
      v
  resources::<Type>Asset                (CPU data + metadata + handle)
      |
      v
  stored in AssetManagerRuntime's cache, returned as std::shared_ptr<Asset>

stage 2: GPU upload (render layer, on demand or at pipeline build)
  resource asset (CPU) + graphics::Device
      |
      v
  Renderer / TextRenderer cache        (render-owned object)
      |
      v
  graphics::Texture / Sampler /
  ShaderStages / Pipeline              (RHI objects)
```

The asset cache may hand out the same `shared_ptr<Asset>` to many consumers at
once. Import/finalization happens once per cache entry; GPU upload happens once
per render-layer cache entry and is re-done only when the CPU source changes or
the renderer cache is invalidated.

### Why the split

1. **CPU import never needs a rendering context.** Nothing in an importer or
   finalizer has to wait for a `Device`, a window, or the main thread.
2. **Hot reload can replace CPU data without leaking GPU objects.** The
   resource object is replaced; the render layer sees the new CPU data (via
   reload generation or source pointer) and lazily rebuilds its cache entry.
3. **There is exactly one owner for each GPU object.** `Renderer` owns sprite
   and pipeline GPU objects; `TextRenderer` owns font GPU objects. Assets
   cannot accidentally keep a stale GL texture alive after reload.
4. **Layering stays testable.** Server/headless/editor paths can use importers
   and resources with no GL context.

---

## 3. Boot wiring

Startup is split between the game bootstrap (`engine/src/core/Game.cpp`) and
`AssetModule`.

```text
Game::Run()
  1. AssetModule::RegisterDefaultImporters(m_importerRegistry)
       Texture2DImporter
       TextureAtlasImporter
       FontImporter
       SoundImporter
       ShaderImporter
       AnimationImporter

  2. Load game.json (GameConfigSerializer)
       m_gameConfig.assets: vector<AssetRecord>

  3. resources::RegisterResourceFinalizers(m_finalizers)
       registers finalizer lambdas keyed by AssetType:
       Animation, Sound, Texture2D, TextureAtlas, Shader, Font

  4. Create asset manager
       CATALYST_EDITOR: AssetManagerEditor   (Runtime + import/watch helpers)
       otherwise:       AssetManagerRuntime

  5. For each record in m_gameConfig.assets: m_assets->AddRecord(record)
       AddRecord registers both handle -> record and name -> handle.
       Project records may override engine built-ins by name.

  6. AssetModule::RegisterBuiltinAssets(*m_assets)
       adds one built-in Shader record per entry in BuiltinShaders:
       shader_sprite, shader_light, shader_composite, shader_text
       (record.builtin = true, path "@engine/shaders/<key>", stable handle)

  7. RefreshSettingsHash for each project record (reads sidecar files)
     ClearDirty()

  8. m_renderer->SetAssetManager(m_assets.get())
       Renderer stores the IAssetManager* and calls RefreshShaders()

  9. Editor only: AssetWatcher watches each project asset directory,
     polling every 500ms; file events later call m_assets->Reimport(handle)

 10. Main loop:
       fixed update -> update -> late update -> render
       before each frame:
         - Game checks framebuffer size and calls Renderer::Resize if changed
         - Editor polls watcher and Reimports changed handles
```

`Game` creates the renderer (and `graphics::Device`) before the asset manager
exists, so `Renderer::Init(device, width, height)` only creates the device-side
renderer state. The asset manager is attached later via
`Renderer::SetAssetManager(...)`, which is what triggers loading of the built-in
shader assets and pipeline creation.

### The registries

| Registry | Owner | Maps | Used by |
|---|---|---|---|
| `ImporterRegistry` | `Game::m_importerRegistry` | extension -> `IAssetImporter*`, type -> importer | `AssetManagerRuntime::PreloadCpu` |
| `FinalizerRegistry` | `Game::m_finalizers` | `AssetType` -> `Finalize(handle, const T&)` | `AssetManagerRuntime::PreloadCpu` (built-ins and files) |
| `AssetManagerRuntime` cache | asset manager | `AssetHandle` -> `shared_ptr<Asset>`, state, error | `Acquire`, `PreloadCpu`, `Release`, ... |

Importers and finalizers are registered once and never see a `Device`.

---

## 4. The asset manager contract

`asset::IAssetManager` (in
`engine/include/engine/assets/manager/IAssetManager.hpp`) exposes only CPU
asset operations. There is no `EnsureGpu`, `IsGpuReady`, or `ReleaseGpu`.

### Handles, records, and names

- An `AssetHandle` is the identity of an asset; it is immutable for the
  lifetime of the object and is the key for caches.
- An `AssetRecord` holds handle, `AssetType`, relative path, name, state
  (`Valid`, `Missing`, `Broken`), settings hash, dependency handles, and the
  `builtin` flag.
- `FindByName(name)` resolves the name table; `FindByPath(relativePath)`
  resolves a path (used by editor/import paths).
- `Acquire<T>(handle)` calls `AcquireRaw(handle)`, checks
  `asset->Type() == T::StaticType()`, then `static_pointer_cast<T>`.
  A type mismatch returns `nullptr` rather than throwing.

### Loading: `PreloadCpu` / `AcquireRaw`

`AcquireRaw(handle)` simply delegates to `PreloadCpu(handle)`. `PreloadCpu` is
the single load-or-return path:

```text
PreloadCpu(handle)
  lock m_mutex
  if cache has entry -> return it
  while another thread is importing handle -> wait on m_cv, retry cache
  lookup record; unknown -> Failed(Internal)
  record state != Valid -> Failed(FileNotFound)
  if builtin:
      skip importer; data = builtin::CreateImportData(record.name)
  else:
      find importer by path extension; missing -> Failed(UnsupportedFormat)
      load sidecar settings via LoadSidecarSettings(absPath, importer)
      compare/store settingsHash; log if changed
      data = importer->Import({absPath, settings}).Value()
  unlock m_mutex during import/finalize (so other handles can load in parallel)
  try:
      asset = m_finalizers.Finalize(handle, *data)
      if null -> Failed(Internal)
      exceptions -> Failed(Internal)
  lock m_mutex
  update record settingsHash if needed
  inflight.erase(handle)
  failure ? cache.MarkFailed(...) : cache.Insert(handle, asset, Loaded)
  notify_all
  return asset (shared_ptr<Asset> or nullptr)
```

Important consequences:

- `PreloadCpu` is the only function that runs importers/finalizers. It does no
  GPU work, and the mutex is released around the import/finalize work, so it is
  safe to call from background/editor loading paths.
- `Acquire<T>` returns the cached `shared_ptr` if the entry is already loaded.
- `Release(handle)` drops the cache entry only when no consumer holds a
  `shared_ptr`. The asset object dies when the last reference goes away.
- `Retry(handle)` is a no-op unless the current state is `Failed`; it clears
  and re-runs `PreloadCpu`.
- `Reimport(handle)` drops the cached entry unconditionally, clears external
  references it held, runs `PreloadCpu`, logs a warning if it failed, and
  increments `m_reloadGeneration`.
- `GetReloadGeneration()` is the render layer's invalidation signal. It is
  monotonic and bumps on every reimport attempt.
- `RefreshSettingsHash(handle)` recomputes the sidecar settings hash without
  reimporting.
- Editor-only helpers (`ImportAsset`, watcher event handling) live in
  `AssetManagerEditor` or `AssetWatcher`; the GPU-facing contract is unchanged.

### Sidecar settings

For file-backed assets, importer settings are loaded through
`LoadSidecarSettings` from a sidecar file next to the asset. The resulting hash
is stored on the record. If the hash differs from the previous value, the
manager logs a settings change. `PreloadCpu` builds an `ImportRequest` with
the absolute path (`projectRoot / record.path`) and the settings object.

Built-in assets never touch the filesystem or an importer: their
`ImportResult` is constructed directly by `builtin::CreateImportData(name)`
from embedded shader sources, then passed through the same finalizer
(`ShaderFinalizer`).

---

## 5. Handling each `AssetType`

`AssetType` is defined in `engine/include/engine/assets/core/AssetType.hpp`:

```cpp
enum class AssetType : std::uint16_t {
  None = 0,
  Font,
  Texture2D,
  TextureAtlas,
  Shader,
  Sound,
  Animation,
  Prefab,
  Scene,
};
```

Type-by-type summary:

| Type | Importer | ImportResult | Finalizer -> CPU Asset | Consumer | GPU owner / form |
|---|---|---|---|---|---|
| `Texture2D` | `Texture2DImporter` (`.png`, `.jpg`, `.jpeg`) | `Texture2DImportResult` (width, height, format, `pixelBytes`, `magFilterLinear`) | `Texture2DFinalizer` -> `resources::Texture2DAsset` (`TextureSpecification`, `m_cpuPixels`) | `Renderer::GetTexture`, `PlayingState` | `Renderer::m_textureCache` -> `render::Texture` -> `graphics::Texture` + `graphics::Sampler` |
| `TextureAtlas` | `TextureAtlasImporter` (`.atlas` + `TextureAtlasBuilder`) | `TextureAtlasImportResult` (width, height, `rgba8`, named `AtlasRegion`s) | `TextureAtlasFinalizer` -> `resources::TextureAtlasAsset` (CPU pixels + region name -> id map) | `Renderer::RenderSprites`, `PlayingState::DrawWorldGrid`, `AnimationLibrary::AddStrip` | `Renderer::GetTexture` (same cache as Texture2D) -> `render::Texture` |
| `Font` | `FontImporter` (`.ttf`) | `FontImportResult` (atlas size, R8 coverage pixels, `GlyphCpu` glyphs, `firstCodepoint`, metrics, `textHeight`) | `FontFinalizer` -> `resources::FontAsset` (`shared_ptr<const FontImportResult> cpu`) | `TextRenderSystem` -> `TextRenderer::Draw` | `TextRenderer::m_fontCache` -> `render::Font` (legacy GL texture + glyph map) |
| `Shader` | `ShaderImporter` (GLSL files) for files; `builtin::CreateImportData` for built-ins | `ShaderImportResult` (`vertexSource`, `fragmentSource`, `debugName`) | `ShaderFinalizer` -> `resources::ShaderAsset` (`shared_ptr<const ShaderImportResult> cpu`) | `Renderer::RefreshShaders`, `render::builtin::AcquireShader`, `TextRenderer::SetShader` (legacy) | `Renderer::m_shaderStages` -> `graphics::ShaderStages` -> `graphics::Pipeline`; `TextRenderer` legacy `render::Shader` for text override |
| `Sound` | `SoundImporter` (audio files via miniaudio) | `SoundImportResult` (`absolutePath`, sample rate, channels, frame count) | `SoundFinalizer` -> `resources::SoundAsset` (source path + metadata) | `AudioSystem`, `PlayingState` `MusicPlayer` | none (audio engine decodes/plays from `sourcePath`; no GPU object) |
| `Animation` | `AnimationImporter` (JSON `.anim`) | `AnimationImportResult` (`name`, `duration`, parsed tracks/keyframes) | `AnimationFinalizer` -> `resources::AnimationAsset` (`animation::Track`s, name, duration, loop) | CPU animation systems; current sample builds `AnimationLibrary` directly from atlas strips | none |
| `Scene` | no importer in `AssetModule` | none | no finalizer (`AssetFinalizer` logs error) | `engine::scene::SceneSerializer` uses scene JSON separately | none |
| `Prefab` | no importer in `AssetModule` | none | no finalizer (`AssetFinalizer` logs error) | not wired | none |
| `None` | n/a | n/a | no finalizer | n/a | n/a |

The two finalizer entry points are consistent:

- `resources::RegisterResourceFinalizers(FinalizerRegistry&)` registers lambdas
  for all supported types in `engine/src/resources/finalizer/RegisterResourceFinalizers.cpp`.
- `resources::AssetFinalizer::Finalize(handle, ImportedAssetDataPtr)` is a
  manual `switch (data->GetAssetType())` wrapper used where a single
  non-template entry point is convenient. Unsupported types log an error and
  return `nullptr`.

### 5.1 Texture2D

```text
file.png / file.jpg
  -> Texture2DImporter::Import
       decodes with stb_image; fills Texture2DImportResult
         width, height
         format (RGB8 or RGBA8)
         pixelBytes (packed tightly)
         magFilterLinear
  -> Texture2DFinalizer::Finalize
       validates non-empty pixels and non-zero width/height
       maps asset::TextureFormat -> resources::ImageFormat
       builds resources::TextureSpecification { width, height, format, magFilterLinear }
       creates resources::Texture2DAsset via Texture2DAsset::Create(handle, spec, Buffer)
         copies Buffer into m_cpuPixels
```

CPU resource (`resources::Texture2DAsset`, derives from
`resources::TextureAsset`):

- `GetSpecification()`, `GetWidth()`, `GetHeight()`, `CpuPixels()`,
  `HasCpuData()`, `KeepsCpuData()`.
- No GL handle, no `Device` reference, no upload method.

GPU side:

```text
Renderer::GetTexture(const resources::TextureAsset &asset)
  SyncReloadGeneration()            // clears cache if reload generation changed
  key = asset.Handle()
  if m_textureCache contains key -> return cached render::Texture*
  read asset.GetSpecification() and asset.CpuPixels()
  reject if width/height == 0 or pixels empty
  make render::Texture
  texture->Upload(*m_device,
                  width, height,
                  spec.format,
                  pixels.data(),
                  generateMipmaps = true)
  cache in m_textureCache[handle]
  return raw pointer (owned by Renderer)
```

`render::Texture::Upload` (in `engine/src/render/texture/Texture.cpp`) maps
`resources::ImageFormat` to `graphics::Format` locally:

| `resources::ImageFormat` | `graphics::Format` |
|---|---|
| `R8` | `R8_Unorm` |
| `RGB8` | `RGB8_Unorm` |
| `RGBA8` | `RGBA8_Unorm` |
| `RGBA32F` | `RGBA32_Float` |
| `None` | `Undefined` (upload rejected) |

It creates `graphics::Texture` with `TextureUsage::Sampled` and
`mipmaps` enabled, uploads level 0 with `SetData`, optionally calls
`GenerateMipmaps()`, and creates a `graphics::Sampler` (currently linear
min/mag/mipmap, clamp-to-edge). The current upload path always requests
mipmaps and uses linear filtering; `magFilterLinear` is carried on the CPU
specification but the shared `render::Texture` path does not branch on it yet.

Caller rule: the returned `const render::Texture*` is owned by `Renderer` and
is valid only until the next cache clear (a reload generation change) or
renderer destruction. Do not store it in an asset or a long-lived ECS
component.

### 5.2 TextureAtlas

```text
file.atlas (references source images/regions)
  -> TextureAtlasImporter + TextureAtlasBuilder
       assembles regions into one RGBA8 image
       fills TextureAtlasImportResult
         width, height
         rgba8
         regions: vector<pair<name, math::AtlasRegion>>
  -> TextureAtlasFinalizer::Finalize
       validates non-empty image and non-zero size
       spec = { width, height, RGBA8, magFilterLinear = false }
       creates resources::TextureAtlasAsset
         assigns CPU pixels via AssignCpuPixels(spec, rgba8)
         assigns named regions via AssignRegion(name, region)
```

CPU resource (`resources::TextureAtlasAsset`, also derives from
`TextureAsset`):

- `GetRegion(name)`, `GetRegionId(name)`, `GetRegionById(id)`,
  `GetRegionNameById(id)`, `RegionCount()`.
- Pixels are accessed through the base `TextureAsset` API.
- No GPU state.

GPU use:

- `Renderer::RenderSprites(scene, assets)` resolves each sprite's atlas handle
  through `assets->Acquire<resources::TextureAtlasAsset>(handle)`, looks up
  the region by name, then calls `Renderer::GetTexture(*atlas)`. The upload and
  caching are identical to a Texture2D (same `m_textureCache`, keyed by the
  atlas handle).
- `PlayingState::DrawWorldGrid` calls `renderer.GetTexture(atlas)` once and
  passes the pointer to `Renderer::Draw` for each grid cell.
- `AnimationLibrary::AddStrip` reads the CPU atlas to derive strip regions;
  it does not need a GPU texture.
- Sprite instances record the `uvMin`/`uvMax` from the atlas region; the GPU
  bind happens later in `Renderer::ExecuteSprite` using the cached
  `render::Texture`.

### 5.3 Font

```text
file.ttf
  -> FontImporter
       rasterizes glyphs and packs a coverage atlas with stb_truetype
       fills FontImportResult
         atlasWidth, atlasHeight
         atlasPixels (R8 coverage, width * height bytes)
         glyphs: vector<GlyphCpu>   // quad positions + UVs + advance
         firstCodepoint, textHeight
         ascent, descent, lineGap
  -> FontFinalizer::Finalize
       validates atlasPixels.size() == atlasWidth * atlasHeight
       creates resources::FontAsset
       FontAsset::cpu = shared_ptr<const FontImportResult>(copy)
```

CPU resource (`resources::FontAsset`):

- `cpu` is a `shared_ptr<const asset::FontImportResult>`.
- `TextHeight()` and `HasCpuData()` are CPU helpers.
- Nothing on the asset is GL-specific.

GPU side (`engine::render::TextRenderer`):

```text
TextRenderSystem(reg, assets, textRenderer, projection)
  for each entity with TextComponent + Transform:
    auto font = assets.Acquire<resources::FontAsset>(text.font)
    textRenderer.Draw(*font, text, ...)

TextRenderer::Draw(fontAsset, text, ...)
  gpu = GetOrUploadFont(fontAsset)
  TextLayout::BuildTextBatch(*gpu, text, ...)
  legacy GL draw (VAO/VBO, shader override, font atlas texture)
```

`TextRenderer::GetOrUploadFont` maintains
`m_fontCache: unordered_map<AssetHandle, FontCacheEntry>` where each entry
holds:

```cpp
struct FontCacheEntry {
  std::shared_ptr<const asset::FontImportResult> cpu; // source identity
  std::unique_ptr<Font> gpu;                         // render-owned atlas + glyphs
};
```

- On first draw for a handle it uploads `atlasPixels` into a `render::Font`
  (`UploadAtlasFromR8`), fills glyphs (converting `GlyphCpu` UVs and positions
  to `render::Glyph`), and stores metrics.
- On later draws it reuses the cached GPU font only if `entry.cpu ==
  fontAsset.cpu` (same CPU source pointer). A hot-reloaded `FontAsset` has a
  new `cpu` shared pointer, so the next draw re-uploads and replaces the GPU
  font.
- Text shader override: `PlayingState::RefreshTextShader` acquires the built-in
  `shader_text` as a `resources::ShaderAsset` and calls
  `TextRenderer::SetShader(ShaderAsset*)`. That path still compiles through the
  legacy `render::Shader` (GL) inside `TextRenderer`; it is not yet an RHI
  `ShaderStages` path. The font atlas and draw calls in `TextRenderer` are also
  still direct GL/legacy code while the GPU cache ownership has moved into the
  render layer.

### 5.4 Shader

```text
file.vert.glsl + file.frag.glsl
  -> ShaderImporter::Import
       reads both sources
       fills ShaderImportResult { vertexSource, fragmentSource, debugName }
  -> ShaderFinalizer::Finalize
       rejects empty vertex or fragment source
       creates resources::ShaderAsset
       ShaderAsset::cpu = shared_ptr<const ShaderImportResult>(copy)

built-in shader
  AssetModule::RegisterBuiltinAssets adds records:
    shader_sprite, shader_light, shader_composite, shader_text
  PreloadCpu sees record.builtin == true:
    builtin::CreateImportData(name)
      lookup key ("sprite", "light", "composite", "text")
      read embedded sources from generated EmbedShaders.inc
      return ShaderImportResult with debugName "builtin/<key>"
    same finalizers path: ShaderFinalizer::Finalize -> ShaderAsset
```

`builtin::HandleOf(name)` derives a stable handle from the synthetic path
`@engine/shaders/<key>`, so built-in handles survive saves and reloads.
`resources::builtin::AcquireShader(assets, name)` tries
`AcquireByName<ShaderAsset>(name)` first, then falls back to the stable handle.

CPU resource (`resources::ShaderAsset`):

- `cpu` points at the `ShaderImportResult` text.
- `DebugName()` returns the debug name or `"Unknown"`.

GPU side (`engine::render::Renderer`):

- `m_shaderStages: unordered_map<AssetHandle, unique_ptr<graphics::ShaderStages>>`
- `m_shaderSources: unordered_map<AssetHandle, shared_ptr<const ShaderImportResult>>`
  (source-identity check, same idea as the font cache)
- `GetOrCreateShaderStages(asset)`:
  - returns existing stages if the handle is cached and `m_shaderSources[handle]
    == asset.cpu`;
  - otherwise creates `graphics::ShaderStagesCreateInfo` with vertex and
    fragment stages from `asset.cpu->vertexSource`/`fragmentSource`, calls
    `m_device->CreateShaderStages(info)`;
  - caches both stages and source pointer, or logs and erases on failure.
- `RefreshShaders()` acquires the three renderer built-ins
  (`shader_sprite`, `shader_light`, `shader_composite`), resets cached
  pipelines/stages/sources/textures, and calls `RebuildPipelines()`, which
  creates the sprite, light, and composite `graphics::Pipeline` objects from
  those shader stages and the bind-group layouts.
- `TextRenderer::SetShader` also accepts a `ShaderAsset*` for the text override,
  but compiles it through the legacy `render::Shader` as noted above.

Consumer rule: consumers do not compile shaders and do not own `ShaderStages`.
They acquire a `ShaderAsset` from the asset manager (for built-ins, usually
through `builtin::AcquireShader`) and hand it to the render layer.

### 5.5 Sound

```text
file.wav / file.mp3 / ... (miniaudio-supported)
  -> SoundImporter
       opens with ma_decoder, queries sample rate, channels, frame count
       fills SoundImportResult { absolutePath, sampleRate, channels, frameCount }
       note: does not keep decoded PCM in the asset
  -> SoundFinalizer::Finalize
       creates resources::SoundAsset
         sourcePath = absolutePath
         sampleRate, channels
         durationSeconds = frameCount / sampleRate (when known)
```

CPU resource (`resources::SoundAsset`): path + metadata only. No audio buffer
and no GPU state.

Consumers:

- `engine::systems::AudioSystem` (ECS) calls
  `assets.Acquire<resources::SoundAsset>(clip)` and passes it to
  `audio::AudioEngine::Get().PlayOneShot(sound, volume)`.
- `PlayingState` loads background music by constructing
  `audio::MusicPlayer` and calling `Load(bgm->sourcePath.string())`.

Audio decoding/streaming is owned by `engine_audio` at playback time; it is
not part of the graphics pipeline. Reimport replaces the `SoundAsset`
(possibly a new path) and consumers re-acquire on next use.

### 5.6 Animation

```text
file.anim (JSON with "Animation", optional "Duration", "Tracks")
  -> AnimationImporter
       parses tracks/keyframes into parsed value variants
       fills AnimationImportResult { name, duration, tracks }
  -> AnimationFinalizer::Finalize
       converts ParsedTrack -> animation::Track
       resolves property names through TrackPropertyFromString
       converts keyframe variants, sorts each track's keyframes
       creates resources::AnimationAsset { tracks, name, duration, loop }
```

CPU resource (`resources::AnimationAsset`) holds parsed animation tracks only;
there is no GPU counterpart.

Current consumer note: the shipped game scene builds its sprite animation
clips from the texture atlas via `animation::AnimationLibrary::AddStrip`
(`PlayingState::BuildAnimations`), using `TextureAtlasAsset` regions. The
`AnimationAsset` path is a CPU resource available to systems that animate
transforms/properties; it does not require the render layer.

### 5.7 Scene / Prefab / unsupported types

- `AssetType::Scene` and `AssetType::Prefab` are reserved in the enum and
  serialized in `game.json`, but `AssetModule` registers no importer and
  `RegisterResourceFinalizers` registers no finalizer for them.
- `AssetFinalizer::Finalize` logs
  `no finalizer for type ...` and returns `nullptr`; `PreloadCpu` records a
  failure (or the importer lookup fails first with
  `UnsupportedFormat`).
- Scenes are currently loaded/saved through `engine::scene::SceneSerializer`
  (scene JSON), not through the asset manager.
- Adding a new asset type requires four things: an `AssetType` value, an
  `IAssetImporter` registered in `AssetModule::RegisterDefaultImporters`,
  an `ImportResult`/`ImportedAssetData` struct, and a finalizer registered in
  `RegisterResourceFinalizers`. GPU handling, if needed, is a separate render
  layer cache keyed by the asset handle.

---

## 6. How consumers talk to the render layer

The game and ECS systems never call `graphics::Device` for asset-derived
resources. There are two communication directions:

```text
game / ECS                     asset manager              render layer
    |                               |                          |
    | Acquire<T>(handle) ---------->|  returns CPU asset       |
    |<------------------------------|  shared_ptr<T>           |
    |                                                          |
    | Renderer::Draw(..., const render::Texture*, uvMin, uvMax)|
    |--------------------------------------------------------->|
    |          or Renderer::GetTexture(const TextureAsset&)    |
    |--------------------------------------------------------->|
    |<---------------------------------------------------------|
    |    returns render-owned const render::Texture* (cached)  |
    |                                                          |
    | TextRenderer::Draw(const FontAsset&, ...)                |
    |--------------------------------------------------------->|
    |        (TextRenderer acquires/uploads its own GPU font)  |
```

Concrete entry points in the current code:

- `Renderer::GetTexture(const resources::TextureAsset&)` - shared entry point
  for `Texture2DAsset` and `TextureAtlasAsset`.
- `Renderer::Draw(position, scale, rotation, color, const Texture* texture,
  uvMin, uvMax, layer)` - submits a sprite command; the texture pointer is
  whatever `GetTexture` returned (or `nullptr` to use the default texture
  during `ExecuteSprite`).
- `Renderer::RenderSprites(scene, assets)` - the renderer itself resolves
  sprite atlas handles from the asset manager and calls `GetTexture`.
- `Renderer::RenderLights(scene)` - ECS lights -> light buffer -> light pass;
  does not use assets.
- `TextRenderer::Draw(const resources::FontAsset&, ...)` - the text renderer
  owns the GPU font cache; the caller only supplies the CPU `FontAsset`.
- `Renderer::SetAssetManager(IAssetManager*)` - connects reload-generation
  tracking and built-in shader acquisition.

Rules for callers:

1. Acquire the CPU resource with `Acquire<T>` / `PreloadCpu`; keep it alive via
   `shared_ptr` while you use it.
2. Ask the render layer for the GPU form; do not cache GPU pointers across
   reloads.
3. Do not include `engine/graphics/*` or `glad` in game/ECS code for normal
   asset rendering. (`PlayingState` currently includes `glad/gl.h` only for
   legacy integration around ImGui/text; the asset pipeline itself goes
   through `Renderer`/`TextRenderer`.)
4. Do not attempt to put a `Device&` or `graphics::Texture` into an asset or
   resource. If a new asset needs GPU state, add a cache keyed by its handle
   in the render layer and invalidate it on reload generation change or source
   pointer change.

---

## 7. Hot reload and resize

### 7.1 Hot reload flow

Editor builds (`CATALYST_EDITOR`) watch project asset directories. The manual
"Force Reimport" button and the file watcher both call
`IAssetManager::Reimport(handle)`.

```text
file change (watcher) or UI button
   |
   v
AssetManagerRuntime::Reimport(handle)
   clear cache entry for handle, drop local old shared_ptr
   PreloadCpu(handle)
       new importer/finalizer run -> new CPU Asset (new shared_ptr)
       cache.Insert(new asset)
   ++m_reloadGeneration
   |
   +--> Renderer sees generation change on next SyncReloadGeneration():
   |      called at BeginFrame() and at GetTexture()
   |      RefreshShaders():
   |        clear pipelines, m_textureCache, m_shaderStages, m_shaderSources
   |        re-acquire built-in shader assets
   |        RebuildPipelines()
   |      -> next GetTexture lazily re-uploads new CPU pixels
   |      -> next shader use lazily compiles new CPU sources
   |
   +--> TextRenderer: no generation tracking; it compares
   |      entry.cpu == fontAsset.cpu on each Draw. New FontAsset CPU
   |      pointer mismatches -> GPU font re-uploaded on next draw.
   |      (Stale entries for handles no longer drawn are not evicted
   |      until renderer destruction; cache entries are small.)
   |
   +--> PlayingState::OnUpdate compares assets->GetReloadGeneration() with
          m_lastReloadGen; when changed, calls ReloadAssets(game):
            - RefreshTextShader(game): re-acquires builtin text shader
              and calls m_textRenderer.SetShader(...)
            - re-acquires TextureAtlasAsset for the scene atlas
              (if unavailable, logs and keeps the previous CPU atlas)
            - rebuilds AnimationLibrary from the new atlas
            - re-applies sprite regions and text font handles
   |
   +--> Audio consumers re-acquire SoundAsset on next use; MusicPlayer
          is not automatically restarted by the asset reload path in the
          sample game (PlayingState only reloads music on OnEnter).
```

Key points:

- Reload is CPU-first: the asset manager always produces a new CPU asset,
  regardless of whether any renderer exists.
- `Renderer` invalidation is global per generation change: all cached GPU
  textures and shader stages are dropped and rebuilt lazily. This is simple
  and safe; per-handle invalidation can be added later if reload cost matters.
- `GetTexture` calls `SyncReloadGeneration()` before consulting the cache, so
  a caller that reuses a stale `render::Texture*` across a reload must fetch
  it again through `GetTexture`.
- `TextRenderer` cache invalidation is per handle via CPU source pointer
  identity, so a reloaded font updates on next draw without clearing unrelated
  fonts.
- `Reimport` increments the generation even if the reload fails; the warning
  is logged and the missing entry stays failed until the next successful
  import/retry. Consumers should handle `Acquire` returning `nullptr`.

### 7.2 Resize flow

```text
window framebuffer size changes
   |
   +-- event path: Window::events.onResize -> StateManager.OnResize
   |      -> PlayingState::OnResize -> Renderer::Resize(fb.x, fb.y)
   |
   +-- main loop poll: Game compares framebuffer size with Renderer size
          -> Renderer::Resize(fb.x, fb.y)
   |
   v
Renderer::Resize(width, height)
   if unchanged -> return
   m_width = width; m_height = height
   EnsureRenderTargets()   // recreate scene/light render targets if size differs
   SetTileCounts(width, height) // light tile grid dimensions
```

Resize only touches size-dependent render targets and light-tile layout. It
does **not** clear the texture cache or shader/pipeline caches; asset GPU
objects are size-independent. `TextRenderer` is unaffected by resize;
`PlayingState` passes a freshly computed UI projection to `TextRenderSystem`
each frame.

---

## 8. Frame flow (where the pipeline is consumed)

For the sample state (`PlayingState`), one frame looks like:

```text
Game loop
  Game::Run
    fixed update / update / late update
    stateManager.Render(game)
      PlayingState::OnRender(game)
        renderer.BeginFrame(cam)
          SyncReloadGeneration()   // hot-reload cache refresh
          EnsureRenderTargets()
          upload camera viewProjection into frame UBO
          clear draw list / pipeline / flags
        DrawWorldGrid(renderer, bounds, atlas)
          renderer.GetTexture(atlas) -> cached render::Texture*
          renderer.Draw(...) per cell
        renderer.RenderSprites(scene, assets)
          acquire TextureAtlasAsset per atlas handle (CPU)
          GetTexture(*atlas) -> cached render::Texture*
          Texture* + region UVs -> Renderer::Draw (draw list)
        renderer.RenderLights(scene)
          ECS lights -> LightBuffer
        renderer.EndFrame()
          record stages:
            ClearDepth (light-only case)
            Sprite pass (scene RT, sprite pipeline)
            Light pass (light RT, fullscreen light pipeline)
            Composite / Blit (default pass)
          clear per-frame submission state
        TextRenderSystem(reg, assets, m_textRenderer, uiProjection)
          Acquire<FontAsset>(text.font)
          m_textRenderer.Draw(*fontAsset, ...)
            GetOrUploadFont(fontAsset) -> cached render-owned Font
            legacy GL text draw
    ImGui rendering, screenshot capture/present (DEBUG), SwapBuffers
```

Asset CPU data is loaded before rendering; GPU objects are created either
lazily inside `RenderSprites`/`TextRenderSystem`/`GetTexture` or at pipeline
rebuild (`RefreshShaders` + `RebuildPipelines`). `Renderer::EndFrame` is where
the recorded passes execute through the RHI; `TextRenderer` currently issues
legacy GL draws immediately after `EndFrame` and before the final present, so
its draw is not part of the RHI render-graph pipeline yet.

---

## 9. Ownership and lifetime summary

| Object | Owner | Created by | Released by | Notes |
|---|---|---|---|---|
| `AssetRecord` | `AssetManagerRuntime` / Editor | `AddRecord` from game config / built-ins | manager destruction | source of truth for handles/paths/names |
| `ImportedAssetData` / `ImportResult` | local to `PreloadCpu` call | importer / builtin | end of `PreloadCpu` (after finalizer) | CPU only, short-lived |
| `resources::Texture2DAsset` / `TextureAtlasAsset` / `FontAsset` / `ShaderAsset` / `SoundAsset` / `AnimationAsset` | asset cache + consumer `shared_ptr`s | finalizer | last `shared_ptr` released, or cache eviction (`Release`/`Reimport`) | CPU only; no Device/GL |
| `render::Texture` (uploaded) | `Renderer::m_textureCache` | `Renderer::GetTexture` | `RefreshShaders` (generation change) / renderer destruction | wraps `graphics::Texture` + `graphics::Sampler` |
| `graphics::ShaderStages` | `Renderer::m_shaderStages` | `Renderer::GetOrCreateShaderStages` | `RefreshShaders` / renderer destruction | compiled from `ShaderAsset::cpu` |
| `graphics::Pipeline` | `Renderer` (`m_spritePipeline`, `m_lightPipeline`, `m_compositePipeline`, ...) | `RebuildPipelines` | `RefreshShaders` / renderer destruction | depends on shader stages and layouts |
| `render::Font` (uploaded) | `TextRenderer::m_fontCache` | `GetOrUploadFont` | text renderer destruction | legacy GL texture + glyph map; refresh by CPU source pointer mismatch |
| legacy `render::Shader` (text override) | `TextRenderer::m_shader` | `TextRenderer::SetShader` | next `SetShader` / text renderer destruction | separate from RHI shader stages |
| `graphics::Device` / swapchain | `Game` (`m_mainDevice`, plus capture device in DEBUG) | `Game::Run` | `Game` teardown | renderers are given a non-owning `Device&` |

Destruction order matters at shutdown: stop rendering/consumers first, then drop
the state (which releases caches and their GPU objects while the device is
still alive), then destroy renderer/device. In `Game`, renderer/device
teardown happens after the state manager and before window teardown; do not
keep an asset cache entry or consumer alive past the GL context destruction.

---

## 10. File map

```text
engine/include/engine/assets/
  core/AssetType.hpp              enum + string conversion
  core/AssetHandle.hpp            stable identity, hashing/comparison
  core/Asset.hpp                  base Asset (handle + virtual Type())
  core/AssetRecord.hpp            record metadata + state
  core/ImportedAssetData.hpp      base class for import results
  core/ImportRequest.hpp          absolutePath + settings*
  core/ImportResult.hpp           Ok/Err result wrapper
  core/ImportError.hpp            error codes/path/message
  importer/IAssetImporter.hpp     interface: id, type, extensions, Import()
  importer/ImporterRegistry.hpp   extension/type lookup
  importer/*/                     per-type importer + ImportResult + Settings
  finalizer/FinalizerRegistry.hpp type-keyed finalize dispatch
  builtin/BuiltinShaders.hpp      built-in names, HandleOf, PathOf, CreateImportData
  manager/IAssetManager.hpp       CPU-only asset manager contract
  manager/AssetManagerRuntime.hpp/.cpp  records, cache, PreloadCpu, Reimport
  manager/AssetManagerEditor.hpp/.cpp   editor import helper
  watcher/AssetWatcher.hpp/.cpp   editor directory polling
  AssetModule.hpp/.cpp            default importer + built-in registration
  cache/                          AssetCache + AssetState
  persistence/                    AtomicFileWriter, sidecar/config serializers

engine/include/engine/resources/
  TextureFormat.hpp               ImageFormat + TextureSpecification (CPU)
  TextureAsset.hpp                base CPU texture (spec + pixels)
  Texture2DAsset.hpp              static type + Create/SetData
  TextureAtlasAsset.hpp           CPU pixels + named regions
  FontAsset.hpp                   FontAsset::cpu -> FontImportResult
  ShaderAsset.hpp                 ShaderAsset::cpu -> ShaderImportResult
  SoundAsset.hpp                  path + audio metadata
  AnimationAsset.hpp              parsed animation tracks
  finalizer/*Finalizer.hpp        per-type finalize functions
  finalizer/RegisterResourceFinalizers.hpp/.cpp  registration entry point
  builtin/BuiltinShaderQueries.hpp/.cpp          AcquireShader helper
  engine/src/resources/finalizer/AssetFinalizer.cpp  manual type-switch wrapper

engine/include/engine/graphics/
  Device.hpp, Texture.hpp, Sampler.hpp, ShaderStages.hpp, Pipeline.hpp,
  BindGroup*.hpp, RenderPass.hpp, CommandList.hpp, SwapChain.hpp, Enums.hpp,
  ShaderCompiler.hpp ...
  (RHI contract; backend-neutral, GL backend implementation under
   engine/src/graphics/)

engine/include/engine/render/ + engine/src/render/
  Renderer.hpp/.cpp               GPU caches, pipeline rebuild, frame passes
  TextRenderer.hpp/.cpp           GPU font cache + legacy GL text draw
  texture/Texture.hpp/.cpp        render-owned texture + sampler wrapper,
                                  ImageFormat -> graphics::Format mapping
  text/Font.hpp/.cpp              render-owned legacy GL font atlas/glyph map
  pipeline/                       RenderPipeline, RenderTarget, FullscreenQuad
  sprite/SpriteDrawList, light/   light buffer, tile culler, LightRenderer
```

Current follow-ups (known, not hidden by this doc): `TextRenderer` still uses
legacy GL (`render::Shader`, `render::Font`, direct GL draw) instead of
`graphics::Device` objects; `ShaderImporter`/file shaders have no runtime
consumer requiring a GPU stage beyond `Renderer`'s built-in pipeline set; and
`RenderSprites` resolves atlases from the asset manager per call rather than
pre-resolving sprite handles at scene load.
