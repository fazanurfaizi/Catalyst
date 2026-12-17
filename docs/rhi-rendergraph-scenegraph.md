# Blueprint — RHI, Render Graph, Scene Graph, Platform Handles

**Status:** v2 (re-grounded in the actual working tree)
**Created:** 2026-11-27
**References:** SnapRHI (RHI API shape), erhe (render graph + scene graph), doriax (per-platform window/context split)

> **Path note.** `docs/rhi-*.md` describe the interface as `engine/include/engine/rhi/`.
> The tree actually implements it under `engine/include/engine/graphics/`
> (namespace `engine::graphics`), with the legacy GL renderer moved to
> `engine/include/engine/render/` (namespace `engine::render`). This plan uses the
> real paths. Fixing the docs' paths is part of step 16.

## 0. Decisions locked in

| Decision | Choice |
|---|---|
| SnapRHI | Reimplement a Catalyst-owned RHI modeled on SnapRHI; no SnapRHI dependency. |
| RHI location | `engine/include/engine/graphics` + `engine/src/graphics` (namespace `engine::graphics`). `CATALYST_RHI_BACKEND=opengl\|vulkan`. |
| Legacy renderer | `engine/include/engine/render` + `engine/src/render` (namespace `engine::render`), deleted in step 16. |
| First slice | OpenGL backend first, Vulkan second. Linux first, Windows second. |
| Migration | Strangler: the legacy `render::Renderer` keeps rendering until parity. |
| Scene graph | Hierarchy/transform layer on top of the existing ECS `Registry`. ECS stays source of truth. |
| Platform handles | Keep GLFW for window creation/input; add a backend-neutral `NativeWindowHandle` (+ `GLContext`) and per-OS files under `engine/src/platform/`. Replace GLFW windowing only if ever needed. |

## 1. Current state audit (2026-11-27)

**The tree does not configure.** `cmake --build build -j` fails at `engine/src/render/CMakeLists.txt`:

```
Cannot find source file: RenderGraph.cpp
No SOURCES given to target: engine_render
```

### What exists and works

- **RHI interface + partial GL backend** under `engine/include/engine/graphics/` and `engine/src/graphics/`:
  - Interfaces: `Device`, `DeviceInfo`, `SwapChain`, `CommandList`, `Pipeline`, `PipelineState`, `BindGroup`, `BindGroupLayout`, `RenderPass`, `Texture`, `Buffer`, `Sampler`, `Shader`, `ShaderStages`, `RingBuffer`, `Enums`, `EnumOps`.
  - GL impls (non-empty): `gl/gl_device.cpp` (ctor + info query), `gl/gl_swapchain.cpp` (GLFW swap, capture), `gl/gl_texture.cpp`, `gl/gl_buffer.cpp` (240 lines), `gl/gl_sampler.cpp`, `gl/gl_render_pass.cpp`, `gl/gl_command_list.cpp` (render pass, viewport/scissor; **draw/pipeline/bind groups call `NotYetImplemented`/`abort`**).
  - Resource owners: `Buffer.cpp`, `Sampler.cpp`, `Texture.cpp`, `RenderPass.cpp`.
- **Legacy GL renderer moved to `engine/render`**: all 17 headers now live under `engine/include/engine/render/` in `namespace engine::render`; all sources under `engine/src/render/**`.
- **RHI selection**: root `CMakeLists.txt` defines `CATALYST_RHI_BACKEND` (default `opengl`); `engine/src/graphics/CMakeLists.txt` compiles `gl/*` for `opengl` (sets `CATALYST_RHI_GL`) or `backend/vulkan/*` for `vulkan` (sources do not exist yet).
- **ECS**: `engine/include/engine/ecs/` sparse-set `Registry`, `View`, `ComponentSerializer`. `scene::Scene` is a flat ECS wrapper with a name index.
- **Docs**: `docs/rhi-overview.md`, `docs/rhi-objects.md`, `docs/rhi-implementation.md` (phases 0–10, erhe-derived, with pitfalls and file-level detail).

### Known breakages and holes (all addressed below)

| Area | Problem |
|---|---|
| `engine/src/render/CMakeLists.txt` | Lists ghost files (`RenderGraph.cpp`, `RenderDataList.cpp`, `Camera2D.cpp`, `text/GlyphAtlas.cpp`, `picking/IdPass.cpp`, `debug/DebugRenderer.cpp`, `passes/*.cpp`); lists `RenderTarget.cpp`/`FullscreenQuad.cpp` at wrong paths (they are under `pipeline/`); links nonexistent `engine_engine`. |
| `engine/src/render/**/*.cpp` | Still `#include "engine/graphics/..."` and `namespace engine::graphics`; headers are already `engine/render` / `engine::render`. |
| Legacy consumers | `engine/include/engine/systems/TextRenderSystem.hpp`, `engine/include/engine/components/TextComponent.hpp`, `engine/src/core/Game.cpp`, `engine/include/engine/core/Game.hpp`, `engine/src/resources/{FontAsset,ShaderAsset,TextureAsset}.cpp`, `engine/include/engine/resources/{ShaderAsset,TextureAsset,TextureAtlasAsset}.hpp`, `game/include/game/states/PlayingState.hpp`, `game/src/game/states/PlayingState.cpp` still point at `engine/graphics/...` legacy types (`graphics::Renderer`, `graphics::Shader`, `graphics::Texture`, `graphics::TextRenderer`). |
| RHI missing pieces | `Device.cpp` is **0 bytes** (`Device::Create` undefined). `gl/gl_shader_stages.hpp`, `gl/gl_shader.hpp`, `gl/gl_pipeline.hpp`, `gl/gl_bind_group*.hpp`, `gl/gl_prelude.hpp` are **0 bytes** with no `.cpp`. `GLCommandList` draw calls `abort`. `GLSwapChain::CurrentTexture()` returns `nullptr`. `Texture::Create`/`Graphics` layer `Shader::Create`/`ShaderAsset` need RHI shader API. GL backend links `glfw` for `glfwSwapBuffers`/`glfwGetFramebufferSize`. |
| `engine/src/graphics/CMakeLists.txt` | `vulkan` branch lists `backend/vulkan/VkDevice.cpp` + `VkTexture.cpp` (do not exist); error message prints `CATALYST_GRAPHICS_BACKEND` (typo). `engines_utils` not linked although `Logger.hpp` is used (it gets it transitively via `engine_core`). |
| Platform | `platform::Window` exposes `GLFWwindow *GlfwHandle()`; `Display` and `InputSystem` also depend on `GLFWwindow`/GLFW. No native handle, no per-OS split, no GL context object. `engine/src/platform/CMakeLists.txt` compiles `Display.cpp`, `Window.cpp` for all OSes. |
| Scene | Flat `Scene`; no hierarchy, parent/child, local/world transform split, or transform propagation. `components::Transform` is a single 2D local matrix (`glm::vec2 pos/scale`, `float rotation`). `SceneSerializer` is v1 flat JSON. |
| Tests | Only `tests/asset/*` and `tests/core/test_game_config_serializer.cpp`. No RHI, render-graph, scene, or platform tests. |

### Build/test commands used in every step

```bash
cmake -S . -B build -DCATALYST_RHI_BACKEND=opengl
cmake --build build -j
ctest --test-dir build --output-on-failure
```

---

## 2. Step graph

```
Track 0  [1] green build ──> [2] baseline capture ──────────────────────────────┐
                                                                                │
Track A  (RHI, docs phases 4–10)                                                │
   [1] ──> [3] GL shader/pipeline/bindgroup ──> [4] resources on RHI             │
   [4] ──> [5] SpriteBatch/FullscreenQuad/RingBuffer                            │
   [5] ──> [6] Light + Text renderers ──> [7] Renderer orchestration + gate     │
                                                                                │
Track B  (Render graph, erhe)                                                   │
   [3 or 6] ──> [8] graph core (RHI-free, can start right after 1)              │
   [8]+[7]  ──> [9] graph execution on RHI ──> [10] passes + RenderDataList    │
                                                                                │
Track C  (Scene graph, erhe) — no RHI dep, can start right after 1              │
   [1] ──> [11] hierarchy + transforms + tests ──> [12] serializer/editor/systems│
                                                                                │
Track D  (Platform handles, doriax) — can start right after 1                   │
   [1] ──> [13] NativeWindowHandle + GLContext + Linux ──> [14] Win32 + GLFW hide│
                                                                                │
Track E  (close-out)                                                            │
   [7]+[13]+[14] ──> [15] Vulkan backend ──> [16] legacy removal + docs/CI/perf
```

| Step | Title | Depends on | Parallel with | Size |
|---|---|---|---|---|
| 1 | Finish `graphics`→`render` move, restore green build | — | — | M |
| 2 | Baseline: tests + golden screenshots | 1 | 11, 13 | S |
| 3 | GL backend: shader stages, pipeline, bind groups, `Device::Create` | 1 | 8, 11, 13 | L |
| 4 | Port resource layer (`render::Texture`, `render::Shader`, `RenderTarget`) to RHI | 3 | 8, 11, 13 | L |
| 5 | Port `SpriteBatch`, `FullscreenQuad`; add `RingBuffer` usage | 4 | 8, 11, 13 | M |
| 6 | Port `LightRenderer` and `TextRenderer` | 5 | 8, 11, 13 | L |
| 7 | Port `Renderer` orchestration + game loop; GL boundary gate | 6 | 8, 11, 13 | L |
| 8 | Render graph core (RHI-free) | 1 | 3–7, 11, 13 | L |
| 9 | Render graph execution on RHI | 7, 8 | 11–14 | L |
| 10 | Move passes into graph + `RenderDataList` extraction | 9 | 11–14 | L |
| 11 | Scene graph core (components, `Node`, `TransformSystem`) | 1 | 3–9, 13 | M |
| 12 | Scene serializer v2 + systems/editor/renderer integration | 11 | 3–10, 13 | M |
| 13 | `NativeWindowHandle` + `GLContext`; platform split (Linux) | 1 | 3–12 | M |
| 14 | Win32 handle + platform CMake selection | 13 | 3–12 | S |
| 15 | Vulkan backend (GL parity) | 7, 13, 14 | 10, 12 | L |
| 16 | Legacy removal, boundary gates, docs/ADRs/perf, CI matrix | 7, 10, 12, 14, 15 | — | M |

**Critical path (single agent):** 1 → 2 → 3 → 4 → 5 → 6 → 7 → 9 → 10 → 16 (run 8 in parallel with 3–7, 11/12 and 13/14 in spare cycles, 15 after 7+14).
**Second-agent candidates:** step 8 (graph core) and step 11 (scene graph core) are pure logic with unit tests and no RHI dependency.

---

## Track 0 — Green baseline

### Step 1 — Finish the `graphics` → `render` move, restore green build

**Context brief.** The legacy GL renderer headers were already moved to `engine/include/engine/render/` (namespace `engine::render`), but the `.cpp` files, `render/CMakeLists.txt`, consumers, and `Game` were not finished. Until this is done nothing builds, so no later step can be verified.

**Tasks.**
1. `engine/src/render/CMakeLists.txt`:
   - Replace the source list with only the existing files and correct sub-paths: `Renderer.cpp`, `pipeline/FullscreenQuad.cpp`, `pipeline/RenderTarget.cpp`, `sprite/SpriteBatch.cpp`, `sprite/SpriteDrawList.cpp`, `text/Font.cpp`, `text/TextLayout.cpp`, `text/TextRenderer.cpp`, `lighting/LightRenderer.cpp`, `lighting/LightTileCuller.cpp`. Drop ghost entries (`RenderGraph.cpp`, `RenderDataList.cpp`, `Camera2D.cpp`, `GlyphAtlas.cpp`, `picking/IdPass.cpp`, `debug/DebugRenderer.cpp`, `passes/*.cpp`).
   - Fix links: replace `engine_engine` with the real targets this module uses (`engine_assets engine_resources engine_components engine_scene engine_math engine_utils engine_core`), `PRIVATE glm glad glfw` (only until step 7).
2. Sweep `engine/src/render/**/*.cpp`: `engine/graphics/` → `engine/render/` includes, `namespace engine::graphics` → `namespace engine::render`.
3. Update legacy consumers to `engine/render/...` + `engine::render`:
   - `engine/include/engine/resources/ShaderAsset.hpp` → include `engine/render/gl/Shader.hpp`, member `std::shared_ptr<render::Shader>`; `engine/src/resources/ShaderAsset.cpp` → `render::Shader`.
   - `engine/include/engine/resources/TextureAsset.hpp` and `TextureAtlasAsset.hpp` → `engine/render/texture/Texture.hpp`, `render::Texture`; `engine/src/resources/TextureAsset.cpp` → `render::Texture{}`.
   - `engine/src/resources/FontAsset.cpp` → `engine/render/text/Font.hpp`.
   - `engine/include/engine/components/TextComponent.hpp` → `engine/render/text/TextAlignment.hpp`.
   - `engine/include/engine/systems/TextRenderSystem.hpp` → `engine/render/TextRenderer.hpp`, `render::TextRenderer`.
   - `engine/include/engine/core/Game.hpp` / `engine/src/core/Game.cpp` → `engine/render/Renderer.hpp`, `render::Renderer`.
   - `game/include/game/states/PlayingState.hpp`, `game/src/game/states/PlayingState.cpp` → `engine/render/...`, `render::Renderer`/`render::TextRenderer`.
4. `engine/include/engine/resources/ShaderAsset.hpp` previously included `engine/graphics/Shader.hpp` (the *new* RHI shader); confirm it now uses the legacy `render` shader until step 4 replaces it with RHI `ShaderStages` + `Pipeline`.
5. Fix obvious RHI build landmines so `opengl` configures: in `engine/src/graphics/CMakeLists.txt` fix the else-message typo (`CATALYST_RHI_BACKEND`), leave the `vulkan` branch failing with a clear `FATAL_ERROR("vulkan backend not implemented (step 15)")` until step 15, and either remove the broken `#include "engine/graphics/vk/vk_texture.hpp"` from `engine/src/graphics/Texture.cpp` (it is inside `#elif defined(CATALYST_RHI_VK)`, so it only matters for step 15) or guard it correctly. Confirm `engine/src/graphics/Device.cpp` compiling as an empty TU or delete it until step 3.
6. Delete `engine/src/graphics/CMakeLists.txt.temp` if still present.

**Verify.**
```bash
cmake -S . -B build -DCATALYST_RHI_BACKEND=opengl
cmake --build build -j
ctest --test-dir build --output-on-failure
./build/Catalyst   # window opens, sprite scene renders as before
```

**Exit criteria.** `build/Catalyst` and `build/engine_tests` link; game renders identically to pre-move; `grep -rn 'engine/graphics/\(Renderer\|sprite\|text\|lighting\|pipeline\|gl/Shader\|texture/Texture\)' engine/src engine/include game` is empty; `grep -rn 'namespace engine::graphics' engine/src/render` is empty.

**Rollback.** Single mechanical commit; `git revert` restores the prior layout.

**Reference.** No external reference; pure move completion.

---

### Step 2 — Baseline: tests and golden screenshots

**Context brief.** Every port step below is claimed to be a "pure refactor". That needs an oracle: the current rendered output and the test list before touching the RHI.

**Tasks.**
1. Ensure `tests/CMakeLists.txt` runs and record the passing test count.
2. Add a screenshot hook to `Game` (or a small headless-ish harness): flag `--screenshot <path> --frames <n>`; use the existing `SwapChain::RequestCapture`/`ReadBackCapture` path (`GLSwapChain::CaptureBackBuffer` is implemented) or `glReadPixels` to write a PNG/PPM.
3. Capture 3 golden scenes from the current game: startup/title, one gameplay scene with sprites + lights, one text-heavy UI frame. Store under `tests/golden/` (or `tools/golden/`, not committed as they depend on GPU/driver — document how to regenerate).
4. Note FPS/draw-call counts (`Renderer::DrawCalls()`, `QuadCount()`) for the stress scene.

**Verify.**
```bash
cmake --build build -j
./build/Catalyst --screenshot /tmp/golden_01.ppm --frames 3
```

**Exit criteria.** A repeatable command produces a reference frame; regenerating twice gives identical or near-identical output; test suite baseline recorded in this plan.

**Rollback.** Test-only; drop the flag.

---

## Track A — RHI completion (docs/rhi-implementation.md phases 4–10)

The step-by-step detail for each of steps 3–7 already exists in `docs/rhi-implementation.md` §7–§13 (shader stages, pipeline, bind groups, the resource ports, ring buffer, light/text ports, orchestration, lock-in). Each step below states the delta against the current tree; use those doc sections for the file-level specifics, translating paths `engine/rhi` → `engine/graphics`, `rhi::` → `engine::graphics::`.

### Step 3 — GL backend: shader stages, pipeline, bind groups; `Device::Create`

**Context brief.** `GLCommandList` aborts on `SetPipeline`, `SetBindGroup`, `SetVertexBuffer`, `SetIndexBuffer`, `Draw`, `DrawIndexed`. The GL impl headers for shader/pipeline/bind-group are 0-byte placeholders, and `Device.cpp` is empty so `Device::Create` does not exist. This step makes the RHI usable for a real draw.

**Tasks.**
1. `engine/src/graphics/Device.cpp`: implement `Device::Create(const DeviceCreateInfo&)` dispatch:
   ```cpp
   #if defined(CATALYST_RHI_GL)
   return std::make_unique<GLDevice>(createInfo);
   #elif defined(CATALYST_RHI_VK)
   ...
   #endif
   ```
   Add `Device.cpp` to `engine_graphics` sources (already listed).
2. Fill `gl/gl_shader_stages.hpp/.cpp`: compile/link vertex+fragment GLSL (sources from files or inline string), report errors with shader name, delete shaders after link; use `gl_shader.hpp` as its internal helper.
3. Fill `gl/gl_pipeline.hpp/.cpp`: compile `PipelineCreateInfo` into a GL program + cached uniform locations / UBO bindings; map `PipelineState` (blend, depth, cull, topology, vertex layout) to GL state.
4. Fill `gl/gl_bind_group_layout.hpp/.cpp` + `gl/gl_bind_group.hpp/.cpp`: set ⇄ texture-unit/UBO-slot mapping (`BindGroupLayoutCreateInfo` binding table); `GLCommandList::SetBindGroup` applies it; per-draw uniforms use UBO ranges with dynamic offsets (docs D3).
5. Fill `gl/gl_prelude.hpp/.cpp` if needed for the dispatch/prelude pattern (docs §5.1).
6. Implement `GLCommandList::SetPipeline`, `SetBindGroup`, `SetVertexBuffer`, `SetIndexBuffer`, `Draw`, `DrawIndexed`. Keep `SetVertexBuffer`/`SetIndexBuffer` binding through a cached VAO per pipeline (docs D5); do not cache GL state blindly — use `gl_objects.hpp` helpers.
7. Add `tests/rhi/test_gl_draw.cpp`: a device+offscreen texture, clear to red, draw a fullscreen triangle with a trivial VS/FS, read back one pixel and assert it is the expected colour. Register the test in `tests/CMakeLists.txt` guarded by `CATALYST_RHI_BACKEND STREQUAL "opengl"`. Needs a current GL context: create an offscreen context (GLFW hidden window or EGL/OSMesa) in the test harness.

**Verify.**
```bash
cmake -S . -B build -DCATALYST_RHI_BACKEND=opengl
cmake --build build -j && ctest --test-dir build -R rhi --output-on-failure
```

**Exit criteria.** Offscreen clear + triangle renders through `engine::graphics`; `GLCommandList` contains no `NotYetImplemented` on the draw path; `engine_graphics` still exposes no GL types in public headers (`grep -rn 'GLuint\|glad' engine/include/engine/graphics/*.hpp` empty; `gl/` subdir is allowed).

**Rollback.** RHI is still additive; legacy renderer untouched.

**Reference.** `docs/rhi-implementation.md` §7; SnapRHI `src/backend/opengl/*` for `Device`, `RenderPipeline`, `DescriptorSet`; erhe `erhe_graphics/gl/gl_shader_stages.cpp`, `gl_pipeline.cpp`.

---

### Step 4 — Port the resource layer to RHI

**Context brief.** `render::Texture`, `render::Shader` (legacy), `render::RenderTarget`, and the asset finalizers/`resources` types create GL objects directly (`graphics::Texture{}` / `glGenTextures`). They must go through `graphics::Device` and RHI objects. This is `docs` phase 5.

**Tasks.**
1. `engine/src/render/pipeline/RenderTarget.cpp/.hpp`: own `std::unique_ptr<graphics::Texture>` / `graphics::RenderPass` created via `Device::CreateTexture`/`CreateRenderPass`; drop `GLuint m_fbo` and `glGenFramebuffers`.
2. `engine/src/render/texture/Texture.cpp`: replace/bridge with `graphics::Texture` (create via device, `Upload` from `TextureCreateInfo` + `SetData`); keep the class name for compatibility or replace call sites (`TextureAsset`, `SpriteBatch`) in the same commit.
3. `resources::TextureAsset` / `Texture2DAsset` / `TextureAtlasAsset`: hold `std::unique_ptr<graphics::Texture>` (or shared) instead of `render::Texture`; update finalizers `Texture2DFinalizer.cpp`, `TextureAtlasFinalizer.cpp`.
4. `resources::ShaderAsset`: hold `std::unique_ptr<graphics::ShaderStages>` (plus the reflection/uniform layout needed to build pipelines) instead of `render::Shader`; update `ShaderFinalizer.cpp` and `ShaderAsset.cpp`.
   - **Decision needed here:** bind groups need explicit layout (docs D7). Start with an explicit binding table in `ShaderAsset`/`ShaderImportResult` (e.g. set 0 = per-frame UBO, set 1 = per-draw uniform range + textures) rather than adding a GLSL reflection parser now. Record the layout in `ShaderImportResult` so the Vulkan backend can consume it unchanged.
5. `render/src/assets/builtin/BuiltinShaders.cpp`: keep embedded GLSL sources; loading goes through RHI `ShaderStagesCreateInfo`.
6. Add test: create device, create a `graphics::Texture` from the checkerboard upload, assert `IsValid()` and readback matches; ensure existing asset tests pass with `IsGpuReady()`.

**Verify.**
```bash
cmake --build build -j && ctest --test-dir build --output-on-failure
```

**Exit criteria.** `grep -rn 'glad/gl.h\|glGenTextures\|glCreateShader' engine/src/resources engine/src/assets engine/src/render | grep -v 'pipeline/\|sprite/\|lighting/\|text/\|Renderer.cpp'` empty for resources/assets; assets upload through RHI; legacy rendering still produces step 2 goldens.

**Rollback.** Keep the old GL `render::Texture`/`Shader` classes in place until step 16; revert the resource holders if needed.

**Reference.** `docs/rhi-implementation.md` §8; SnapRHI `Texture`/`ShaderLibrary`/`Sampler` public headers.

---

### Step 5 — Port `SpriteBatch` and `FullscreenQuad`; wire the ring buffer

**Context brief.** `SpriteBatch` uses `render::Texture` + `render::Shader` + direct VAO/VBO/draw calls; `FullscreenQuad` uses a GL program + `glDrawArrays`. Port them to `graphics::CommandList` + `Pipeline` + `BindGroup` and use `graphics::RingBuffer` for per-draw uniforms (already declared in `engine/include/engine/graphics/RingBuffer.hpp`). `docs` phase 6.

**Tasks.**
1. `render/sprite/SpriteBatch.cpp/.hpp`: instance buffer via `Device::CreateBuffer` (persistent mapped or streamed to a `RingBuffer`), pipeline from `PipelineCreateInfo`, bind group for atlas texture + sampler, draw via `Cmd().SetVertexBuffer/SetIndexBuffer/DrawIndexed`.
2. `render/pipeline/FullscreenQuad.cpp/.hpp`: same, fullscreen triangle/quad through RHI; keep API.
3. Implement `RingBuffer` (if `.cpp` is still missing — `engine/include/engine/graphics/RingBuffer.hpp` exists, no `.cpp`): persistent-mapped buffer per frame slot, `Allocate(size, alignment)` returns offset/size, reset in `Device::BeginFrame` for the slot (`m_info.uniformBufferAlignment`).
4. Add `tests/render/test_sprite_batch.cpp` or extend the step 3 RHI test: draw one textured quad to an offscreen RHI texture and read back a centre pixel.

**Verify.**
```bash
cmake --build build -j && ctest --test-dir build --output-on-failure
./build/Catalyst --screenshot /tmp/step5.ppm --frames 3   # compare with golden
```

**Exit criteria.** `SpriteBatch` and `FullscreenQuad` contain no `gl*` calls; visual parity with step 2 golden (pixel tolerance 0–1 per channel for clear + sprite).

**Rollback.** Both classes stay behind their existing headers; revert the two files.

**Reference.** `docs/rhi-implementation.md` §9; erhe `erhe_scene_renderer` sprite batch; SnapRHI `Buffer` persistent mapping.

---

### Step 6 — Port `LightRenderer` and `TextRenderer`

**Context brief.** Light rendering uses `LightBuffer`/`LightTileCuller`/`LightRenderer` with direct GL calls; text uses `Font` (stb_truetype atlas) + `TextRenderer` with direct GL. Both need to go through RHI. `docs` phases 7–8. `Font`/`Glyph`/`TextLayout` (CPU side) should stay unchanged except for atlas texture upload and texture type.

**Tasks.**
1. `render/lighting/LightRenderer.cpp/.hpp`: tile-grid culling stays CPU (`LightTileCuller`); light buffer becomes a `RingBuffer` UBO; draw calls go through `CommandList` + pipelines; no `gl*`.
2. `render/text/Font.cpp/.hpp`: keep stb_truetype rasterization; replace `render::Texture` atlas with `graphics::Texture` and upload via `SetData`; text rendering uses `CommandList`, a pipeline with sampler (nearest/linear per `TextLayout` settings), and dynamic vertex buffer.
3. `render/text/TextRenderer.cpp/.hpp`: move to RHI; drop `glDrawArrays`/shader binds.
4. Extend the offscreen RHI test to render one string and one light tile and assert non-background pixels.

**Verify.**
```bash
cmake --build build -j && ctest --test-dir build --output-on-failure
./build/Catalyst --screenshot /tmp/step6.ppm --frames 3   # compare with golden
```

**Exit criteria.** No `gl*` in `render/lighting` or `render/text`; goldens match within tolerance.

**Rollback.** Revert the two modules; `Renderer` still calls their old interfaces if kept.

**Reference.** `docs/rhi-implementation.md` §10–§11.

---

### Step 7 — Port `Renderer` orchestration and the game loop; enforce the GL boundary

**Context brief.** `render::Renderer` owns `RenderPipeline`/`RenderStage` bitmask logic and calls GL directly; `Game` creates the GL context through `platform::Window` and owns `render::Renderer`. Move the frame through `graphics::Device::BeginFrame/Cmd()/EndFrame`, keep the legacy pass ordering for now (the render graph replaces it in steps 9–10). `docs` phases 9–10.

**Tasks.**
1. `render/Renderer.cpp/.hpp`: acquire `graphics::Device` (created by `Game` or `Renderer::Init`), create `RenderTarget`s through RHI; `BeginFrame`/`EndFrame` delegate to `Device`; replace `ExecuteSprite/Light/Composite/Blit/ClearDepth` with RHI render passes + `CommandList` recording; remove `#include "glad/gl.h"`.
2. `engine/src/core/Game.cpp/.hpp`: create `graphics::Device` (`DeviceCreateInfo{nativeWindow = window->GlfwHandle(), ...}` until step 13 changes this to `NativeHandle()`); pass device to `Renderer`; replace `glfwSwapBuffers`/`window->SwapBuffers` with `Device::EndFrame()` presenting through `SwapChain`; resize goes via `SwapChain::Resize`.
3. `engine/src/platform` / `render/gl`: keep `GLStateCache` and legacy `render/gl/Shader` only if still referenced; delete dead files in a separate cleanup commit.
4. **Boundary gate** (docs §13.1): add a test script `tests/boundary/check_no_gl.sh` or a CTest that greps: no `glad/`, `GLFW/`, `GLuint`, `gl[A-Z]` in `engine/src/render` or `engine/include/engine/render` or `engine/include/engine/graphics/*.hpp` (backend `gl/` subdirs excluded). Wire it into `ctest`.

**Verify.**
```bash
cmake --build build -j && ctest --test-dir build --output-on-failure
./build/Catalyst --screenshot /tmp/step7.ppm --frames 3       # parity with golden
```

**Exit criteria.** All rendering on the game path goes through `engine::graphics`; `render` has no GL includes; `ctest` runs the boundary gate green; FPS within ~10% of step 2 baseline.

**Rollback.** This is the last step before the render graph; tag the commit so the old orchestration is one revert away.

**Reference.** `docs/rhi-implementation.md` §12–§14 (pitfalls list is important here); SnapRHI `Device`/`CommandBuffer` frame model.

---

## Track B — Render graph (erhe reference)

### Step 8 — Render graph core (RHI-free)

**Context brief.** `RenderPipeline`/`RenderStage` currently hard-codes an ordered stage list with attachment bitmasks. erhe's `erhe_rendergraph` replaces this with nodes that declare input/output pins and `Resource_routing` keys; the graph is compiled to an execution order and transient resource table. This step builds that core with no GPU dependency, so it can proceed in parallel with Track A. Note `engine/src/render/CMakeLists.txt` already anticipates `RenderGraph.cpp` and `RenderDataList.cpp` — put the code there (`engine/include/engine/render/graph/`, `engine/src/render/graph/`).

**Tasks.**
1. `engine/include/engine/render/graph/`:
   - `RenderResource.hpp`: `RenderResourceId`, `ResourceKind { Texture, Buffer }`, `TextureDesc`/`BufferDesc` descriptors; graph inputs/outputs (`GraphInputTag`, `GraphOutputTag`).
   - `RenderGraphNode.hpp`: name, input pins, output pins, `virtual void Execute(RenderGraphContext&) = 0`; pin = `{ResourceKey key; ResourceAccess access;}` where `ResourceAccess = {AccessType Read/Write/ReadWrite; Stage Vertex/Fragment/Transfer/ColorAttachment/Depth}` (mirror erhe `resource_routing.hpp` keys + `viewport_texture`, `shadow_maps`, `wildcard` pattern).
   - `RenderGraphBuilder.hpp` / `RenderGraph.hpp`: `AddNode`, `Connect(outputPin, inputPin)`, `SetInput`, `SetOutput`, `Compile()`.
   - `CompiledRenderGraph.hpp`: `std::vector<NodeId> order`, per-node resolved inputs, transient table (`resource → firstUse, lastUse, desc`), alias groups, barrier list (`{resource, before, after, stages}`), and a `GetOutput` table.
2. `Compile()` algorithm:
   - validate pins (single writer, type match, no self-connect),
   - topological sort (deterministic tie-break by insertion order), reject cycles with a clear error,
   - dead-node culling: keep nodes reachable backwards from graph outputs,
   - first/last use per transient, alias groups for non-overlapping lifetimes with compatible descriptors (same desc; no input/output alias).
3. `engine/src/render/CMakeLists.txt`: add `graph/RenderGraph.cpp` (only now that it exists).
4. `tests/render/test_render_graph.cpp`: linear order, fan-out/fan-in, cycle rejection, dead-node cull, alias group correctness, determinism; no GPU required.

**Verify.**
```bash
cmake --build build -j && ctest --test-dir build -R render --output-on-failure
```

**Exit criteria.** Graph compiles deterministically, tests cover all listed cases, `engine/include/engine/render/graph` contains no `graphics/` includes.

**Rollback.** Standalone module; remove from CMake and tests.

**Reference.** `erhe/src/erhe/rendergraph/erhe_rendergraph/{rendergraph_node.hpp,resource_routing.hpp,rendergraph.hpp}` and erhe `src/erhe/graph/node.hpp`; `doc/erhe/rendergraph.md`.

---

### Step 9 — Render graph execution on RHI

**Context brief.** `CompiledRenderGraph` must run on a `graphics::CommandList`: allocate/resolve transient textures, begin/end render passes with load/store ops, emit transitions/barriers, call node `Execute`.

**Tasks.**
1. `RenderGraphContext`: `graphics::Device &`, frame context (`FrameIndex`, swapchain extent), transient resource pool, per-frame `RingBuffer` allocator.
2. `TransientPool`: keyed by `TextureDesc`; reuses textures across frames; honours alias groups; releases at `lastUse`; `Reset()` at frame start.
3. `CompiledRenderGraph::Execute(graphics::CommandList&, RenderGraphContext&)`: iterate `order`; resolve each node's inputs from graph outputs/transients; `CommandList::BeginRenderPass(passDesc)` with resolved `Texture` attachments; call node `Execute`; `EndRenderPass`; insert `CommandList::Transition(res, before, after)` between passes from the barrier list (no-op on GL, real on Vulkan).
4. Render-pass description: `RenderPassDescription` already exists in `RenderPass.hpp`; make sure it carries color/depth attachment load/store ops and can reference transient textures.
5. Test in `tests/render/test_graph_execute.cpp`: graph `Clear → FullscreenQuad → Capture` executes against an offscreen RHI texture and reads back the expected colour (uses GL backend from step 3; skip if `CATALYST_RHI_BACKEND != opengl` for now).

**Verify.**
```bash
cmake --build build -j && ctest --test-dir build -R render --output-on-failure
```

**Exit criteria.** Offscreen graph renders/readback is correct; `render/graph` uses only `graphics::CommandList`/`Device` types; no `gl*` in graph code.

**Rollback.** Execution layer is additive; step 7 orchestration still runs.

**Reference.** erhe `render_target.cpp` + `rendergraph.cpp` (order execution, `Rendergraph_node::execute`), SnapRHI `RenderCommandEncoder`/`RenderPass`.

---

### Step 10 — Move passes into graph nodes and add `RenderDataList`

**Context brief.** Replace the `RenderPipeline`/`RenderStage` bitmask flow in `render::Renderer` (and `RenderStage.hpp`) with graph nodes. Keep `RenderDataList` as the decoupling boundary between ECS/scene and rendering (`engine/include/engine/render/RenderDataList.hpp`, `RenderDataList.cpp` — the CMake skeleton already expects them). This matches `docs` §13.3 "what is now possible without touching call sites" and is where scene graph (step 12) connects.

**Tasks.**
1. `RenderDataList`: `SpriteDraw` (world matrix, colour, atlas texture handle, UV rect, layer), `TextDraw` (font atlas handle, layout), `LightDraw` (pos, colour, radius, intensity, layer). Extraction functions: `Extract(Scene&, const Camera2D&, RenderDataList&)` reading ECS views (`WorldTransform`/`Transform`, `Sprite`, `Light`, `TextComponent`).
2. Culling/sorting: frustum/view bounds + layer; deterministic sort `(layer, texture, depth)`; sprite batching keyed by texture.
3. Nodes in `engine/include/engine/render/passes/` + `engine/src/render/passes/` (one file per pass): `BackgroundPass`, `GameplayPass` (sprites + text), `LightingPass`, `UIPass`, `PostProcessPass`, `BlitPass` (present to swapchain image). Each declares pins and `Execute` records through `CommandList`.
4. `render::Renderer`: build the graph once in `Init`/`Resize`, fill `RenderDataList` per frame, `Compile` on resize, `Execute`; delete `ExecuteSprite/Light/Composite/Blit/ClearDepth` and `RenderPipeline`/`RenderStage` usage from `Renderer` (delete the files in step 16 if nothing else uses them).
5. Parity test: `tests/render/test_scene_parity.cpp` builds a tiny scene, renders via graph to offscreen, compares against step 2 golden or a stored expected hash/tolerance.
6. Stress: `./build/Catalyst --stress 10000` (if existing) or a synthetic test with 10k sprites; record draw calls (`DrawCalls()`, `QuadCount()`) and frame time.

**Verify.**
```bash
cmake --build build -j && ctest --test-dir build --output-on-failure
./build/Catalyst --screenshot /tmp/step10.ppm --frames 3
```

**Exit criteria.** Game renders through the render graph end-to-end; visual output matches step 2 goldens within tolerance; `render::Renderer` no longer contains the stage bitmask logic; draw-call count ≤ step 2 baseline.

**Rollback.** The graph renderer lives behind the same `Renderer` interface; keep the old orchestration until this step's screenshots pass, then delete in one commit.

**Reference.** erhe `src/editor/rendergraph/*` (nodes: `shadow_render_node`, `post_processing`, `overdraw_node`, `viewport_overlay_node`); `docs/rhi-overview.md` §frame flow.

---

## Track C — Scene graph over ECS (erhe reference)

### Step 11 — Scene graph core

**Context brief.** `scene::Scene` is flat; `components::Transform` is a single local matrix (`glm::vec2` pos/scale + rotation). erhe's scene is a node tree (`Node`, `Transform`, `Camera`, `Mesh`, `Light`). Build a hierarchy + transform layer on top of the existing `ecs::Registry` so systems, serialization, and the renderer keep working. Independent of the RHI — can start after step 1.

**Tasks.**
1. New components in `engine/include/engine/components/`:
   - `Parent.hpp`: `struct Parent { ecs::Entity parent; };`
   - `Children.hpp`: `struct Children { std::vector<ecs::Entity> children; };`
   - `LocalTransform.hpp`: 2D for now matching existing gameplay: `glm::vec2 position{0,0}; float rotation{0}; glm::vec2 scale{1,1};` plus `glm::mat4 Matrix() const` (mirror current `components::Transform` math so existing content is unchanged).
   - `WorldTransform.hpp`: `glm::mat4 matrix{1};`
   - `TransformDirty.hpp`: `bool dirty{true};`
   - Register them with `ComponentRegistry::Instance()` next to existing registration (check `engine/src/ecs` / where `Transform` is registered; `ComponentSerializer` registration too).
2. `engine/include/engine/scene/Node.hpp` (+ `engine/src/scene/Node.cpp`): lightweight handle `Node { scene::Scene& scene; ecs::Entity entity; }` with `Parent()`, `Children()`, `SetParent(Node)`, `LocalTransform()`, `SetLocalTransform(...)`, `WorldTransform()`, `CreateChild(name)`, `Destroy()`, `Valid()`, `Entity()`. It is a view over ECS — no ownership of entity lists outside components.
3. `scene::Scene` changes:
   - `ecs::Entity Root()`: created in `Scene` constructor / `Init()`; entities created via `CreateEntity(name, parent = root)` get `Parent`, added to parent's `Children`, `LocalTransform`, `WorldTransform`, `TransformDirty`.
   - `Reparent(child, newParent)`: reject cycles (walk ancestors), detach from old parent's `Children`, attach to new, mark subtree dirty; optional `PreserveWorldPosition` helper.
   - `DestroyEntity`: recursive destruction of `Children` first (or reparent to root — pick recursive, erhe-style; document), remove from parent's `Children`, keep name index consistent.
   - `Root()` is not destroyable.
4. `engine/include/engine/scene/TransformSystem.hpp` (+ `engine/src/scene/TransformSystem.cpp`): `Update(Scene&)` does BFS from root; skips clean subtrees; computes `World = ParentWorld * Local`; clears dirty. Deterministic (children order as stored).
5. Keep `components::Transform` as a deprecated alias / compatibility shim or migrate existing systems (`MovementSystem`, `CameraFollowSystem`, `Rotation`, `Velocity` etc. — grep usages first) in this same step with a mechanical replace. Do **not** keep two competing transform components long-term.
6. `tests/scene/test_scene_graph.cpp`: parent/child transform accumulation (2 levels + 3 levels), dirty propagation, reparent cycle rejection, recursive destroy removes subtree and name index entries, `Root()` invariants, determinism.

**Verify.**
```bash
cmake --build build -j && ctest --test-dir build -R scene --output-on-failure
```

**Exit criteria.** All scene-graph tests pass; `Scene` still supports existing `CreateEntity(name)`/`FindEntity` API; existing gameplay/scene tests compile and pass (update them for the new default-parent behaviour if needed).

**Rollback.** Components are additive; revert `Scene.cpp` changes to keep flat behaviour.

**Reference.** erhe `src/erhe/scene/erhe_scene/{node.hpp,transform.hpp,scene.hpp,node_system.hpp}`.

---

### Step 12 — Scene serializer v2 + integration

**Context brief.** `SceneSerializer` currently dumps flat components; systems (`CameraFollowSystem`, `MovementSystem`, `TextRenderSystem`, editor) read `components::Transform`. Wire the hierarchy through serialization and all consumers.

**Tasks.**
1. `engine/src/scene/SceneSerializer.cpp`:
   - write `version: 2`; per entity `parent` as entity id or name (prefer stable name reference, fall back to index order); write `LocalTransform` (`position`, `rotation`, `scale`); write `WorldTransform` optionally (validated/recomputed on load, not trusted).
   - on load: two passes (create all entities, then set parents), reject missing parents with a log + reparent to root, reject cycles.
   - **v1 compat:** if `version == 1` (or missing), load flat `Transform` → `LocalTransform`, all entities parented to root; recompute world matrices.
2. Update systems that read `Transform` to read `WorldTransform` for rendering/movement targets and write `LocalTransform` for editing (`engine/include/engine/systems/*` implementations — find their `.cpp`/inline bodies first).
3. Editor: `engine/src/editor/AssetEditor.cpp` (if it shows scene entities) — hierarchy tree view with parent/child, create/delete, select; minimal: use `Scene::Root()` + `Children`.
4. Renderer integration: `Extract()` in step 10 should consume `WorldTransform` (guard with `if constexpr`/fallback to `Transform` if step 10 hasn't landed yet — coordinate order; if step 12 lands before step 10, update `Renderer::RenderSprites` directly to read `WorldTransform`).
5. Round-trip test: load fixture v1 scene, save v2, reload, compare world matrices; v2 round-trip idempotent. Add fixture under `tests/scene/fixtures/`.

**Verify.**
```bash
cmake --build build -j && ctest --test-dir build -R scene --output-on-failure
./build/Catalyst   # existing scene loads and renders in the same positions
```

**Exit criteria.** Existing `scene.json`/game scene loads with identical world positions; editor shows/edits hierarchy; v1 and v2 round-trip tests pass.

**Rollback.** Serializer keeps v1 writer behind a flag; loader stays backward-compatible.

---

## Track D — Platform handles (doriax reference)

> From inspecting `doriax`: `libs/` is only vendored third-party code. The useful reference is
> `doriax/engine/platform/{common,linux,win,mac,apple,android,emscripten}` with
> `WindowLinux`/`WindowWin`/`WindowMac`, `VulkanContext` (surface extension + create-surface
> callback + swapchain), `System*`, and `X11`/`Win32` native handle details.

### Step 13 — `NativeWindowHandle` + `GLContext`; platform split (Linux)

**Context brief.** `platform::Window` exposes `GLFWwindow*`, and `Display`/`InputSystem` take `GLFWwindow*`. RHI `DeviceCreateInfo` takes `void *nativeWindow` (GLFW pointer). Vulkan needs a real X11/Win32 handle (`VkSurfaceKHR` creation). Introduce a backend-neutral handle and a per-OS source split while keeping GLFW for window creation/input (lowest-risk path; matches `doriax`'s separation of window vs graphics API).

**Tasks.**
1. `engine/include/engine/platform/NativeWindowHandle.hpp`:
   ```cpp
   struct X11Handle { void *display; unsigned long window; };
   struct WaylandHandle { void *display; void *surface; };
   struct Win32Handle { void *hinstance; void *hwnd; };
   struct CocoaHandle { void *nsWindow; };
   struct HeadlessHandle {};
   using NativeWindowHandle = std::variant<X11Handle, WaylandHandle, Win32Handle, CocoaHandle, HeadlessHandle>;
   ```
   plus `DisplayServer` enum if useful.
2. `engine/include/engine/platform/GLContext.hpp` (opaque, move-only): `Create(NativeWindowHandle)` / `MakeCurrent()` / `NativeHandle()`; on GL/GLFW this wraps GLFW's current context with `isUserTheOwnerOfGLContext`-style ownership: platform creates/destroys the context, RHI never does (matches SnapRHI `DeviceContextCreateInfo`).
3. `Window`: add `NativeWindowHandle NativeHandle() const` implemented with `glfwGetX11Display()/glfwGetX11Window()` (Linux), `glfwGetWin32Window()` (Win), `glfwGetCocoaWindow()` (mac, later); add `GLContext &Context()`. Mark `GlfwHandle()` `[[deprecated]]` (still needed by `GLSwapChain`/`InputSystem` until Vulkan step; see below).
4. Split `engine/src/platform/`:
   - `common/Window.cpp` — shared Window logic (config, events, display mode, focus) using a small internal `WindowImpl` interface.
   - `linux/WindowLinux.cpp` — X11/Wayland specifics (glfwGetX11*, focus/restore, monitor geometry); include `glfw3native.h`.
   - `win/WindowWin.cpp` — `GetWin32Handle` (step 14, can be a stub compiling only on WIN32).
   - `common/Display.cpp`, `linux|win` as needed; `InputSystem` stays GLFW-keycode based (it's already isolated in `engine/input`; keep it, do not rewrite input).
5. `engine/src/platform/CMakeLists.txt`: select sources by `CMAKE_SYSTEM_NAME` (`Linux`, `Windows`, `Darwin`); link `glfw` and `X11` if needed (`glfw3native.h` requires X11 headers only, `glfwGetX11Window` is in `glfw3native.h`).
6. `DeviceCreateInfo`: replace `void *nativeWindow` with `platform::NativeWindowHandle nativeWindow` (or keep `void*` and add `NativeWindowHandle` overload; prefer typed field and update `GLDevice`/`GLSwapChain` call sites + `Device.hpp` comment).
7. `tests/platform/test_native_handle.cpp`: `HeadlessHandle` round-trip via variant; on Linux with `DISPLAY`/`WAYLAND_DISPLAY`, create a `Window` and assert `std::holds_alternative<X11Handle>(w->NativeHandle())` and that `window != 0`; skip (return 0) in headless CI.

**Verify.**
```bash
cmake --build build -j && ctest --test-dir build -R platform --output-on-failure
./build/Catalyst   # opens, renders, resizes, input works
```

**Exit criteria.** `Window` public header no longer includes `<GLFW/glfw3.h>` (`GLFWwindow*` only in `gl/`/platform internals or deprecated accessor); Linux build green; game behaves identically; `NativeHandle()` returns a valid X11 handle.

**Rollback.** Keep `GlfwHandle()` during transition; per-OS split is additive.

**Reference.** `doriax/engine/platform/{linux/WindowLinux.h,common/VulkanContext.h}`, `doriax/engine/platform/win/WindowWin.h`; `glfw3native.h`; SnapRHI GL `DeviceContextCreateInfo::isUserTheOwnerOfGLContext`.

---

### Step 14 — Win32 handle and platform CMake selection

**Context brief.** Complete the Windows side of Track D so step 15 (Vulkan) has a surface path on both target OSes.

**Tasks.**
1. `engine/src/platform/win/WindowWin.cpp`: implement `WindowImpl` against Win32 (or GLFW + `glfwGetWin32Window` for handle extraction, mirroring `WindowLinux`); include `windows.h` only inside `.cpp`; `NativeHandle()` returns `Win32Handle{HInstance, hwnd}`.
2. `GLContext` on Windows (WGL via GLFW, wrapped).
3. `engine/src/platform/CMakeLists.txt` selects `win/*.cpp` on `WIN32`; ensure no X11 headers leak into `win` and no `windows.h` leaks into headers (`grep -rn 'windows.h' engine/include` empty).
4. Cross-compile check if a toolchain is available; otherwise document build command (`cmake -S . -B build-win -DCMAKE_TOOLCHAIN_FILE=...` or Visual Studio preset). CI matrix entry is step 16.
5. Unit test guard: `tests/platform/test_native_handle.cpp` compiles on WIN32 returning `Win32Handle`.

**Verify.**
```bash
# Linux
cmake --build build -j && ctest --test-dir build -R platform
# Windows (CI or local)
cmake -S . -B build-win -A x64 && cmake --build build-win --config Debug
```

**Exit criteria.** Both OSes configure and build `engine_platform`; `NativeHandle()` yields valid per-OS handles; headers remain OS-agnostic.

**Rollback.** `win/` files only; Linux path untouched.

---

## Track E — Second backend and close-out

### Step 15 — Vulkan backend (parity with GL)

**Context brief.** `CATALYST_RHI_BACKEND=vulkan` currently points to nonexistent files. Second backend proves the RHI abstraction; Surface comes from `NativeWindowHandle` (X11/Win32). Shader path: GLSL → SPIR-V at build/import time; the explicit bind-group layout chosen in step 4 must be sufficient (record in `ShaderImportResult`).

**Tasks.**
1. `engine/src/graphics/backend/vulkan/` (or `vulkan/` — pick one and fix the CMake/grep paths; currently CMake says `backend/vulkan/VkDevice.cpp`):
   - `VkDevice`, `VkSwapChain` (real swapchain: acquire/present, resize), `VkCommandList` (record → submit on `EndFrame`; render passes, pipelines, bind groups via descriptor sets, draw/drawIndexed, transitions as pipeline barriers), `VkTexture` (staging upload), `VkBuffer`, `VkSampler`, `VkShaderStages` (SPIR-V modules), `VkPipeline`, `VkBindGroupLayout`/`VkBindGroup` (descriptor sets), `VkRenderPass`.
   - Instance/device creation from `platform::NativeWindowHandle` (`VK_KHR_xlib_surface`/`VK_KHR_win32_surface`), validation layers in Debug, frames in flight fences/semaphores.
2. Shader path: CMake step compiling `*.glsl` → SPIR-V (`glslangValidator` or `shaderc`, find package optional) or a runtime GLSL→SPIR-V step; store `spirv` blob alongside GLSL in embedded builtin shaders (`BuiltinShaders.cpp`) and `ShaderImportResult`. Keep GL compiling GLSL directly.
3. Implement `RingBuffer` on Vulkan (persistent mapped UBO, dynamic offsets); map `RenderPassDescription` load/store; implement `Texture::SetData`/`GenerateMipmaps` on VK.
4. Wire `Device::Create` `#elif defined(CATALYST_RHI_VK)`, `engine/src/graphics/CMakeLists.txt` vulkan branch sources + `find_package(Vulkan REQUIRED)`; update `Texture.cpp` include path; remove the step-1 `FATAL_ERROR` stub.
5. Make the RHI tests (step 3, 4, 9) run on both backends by removing the opengl-only guard; pixel readback via copy-to-buffer.

**Verify.**
```bash
cmake -S . -B build-vk -DCATALYST_RHI_BACKEND=vulkan -DCATALYST_ENABLE_DEBUG=ON
cmake --build build-vk -j && ctest --test-dir build-vk --output-on-failure
./build-vk/Catalyst --screenshot /tmp/vk.ppm --frames 3   # compare with golden
```

**Exit criteria.** Same scene renders on GL and Vulkan; validation layers clean in Debug; no Vulkan types in `engine/include/engine/graphics/*.hpp` (only `vulkan/` subdir); both test suites green.

**Rollback.** `CATALYST_RHI_BACKEND=opengl` remains default; Vulkan is additive.

**Reference.** SnapRHI `src/backend/vulkan/*` (device, swapchain, command buffer, render pass, descriptor set), `doriax/engine/platform/common/VulkanContext.h` for the surface-extension + create-surface pattern.

---

### Step 16 — Legacy removal, boundary gates, docs/ADRs, CI, perf

**Context brief.** Close the strangler: one render path, no GL outside the backend, docs match the tree, CI covers backends/OSes, and perf is checked against the step 2 baseline.

**Tasks.**
1. Delete everything superseded: `render::Shader` legacy (`engine/include/engine/render/gl/*`), `render::Texture` legacy, `RenderPipeline`/`RenderStage`, `RenderTarget` old GL impl, `GLStateCache`, `gl/Shader.cpp`; remove dead files in `engine/src/render` (`gl/` etc.); remove `glad`/`glfw` links from `engine_render` and `engine_platform` where no longer needed (GL backend keeps its own).
2. Remove `render::Renderer` old orchestration paths; `Game` owns `graphics::Device` directly; `engine/src/graphics/CMakeLists.txt[.temp]` gone.
3. **Boundary gates** in `tests/CMakeLists.txt` (CTest scripts):
   - no `glad/`, `GLFW/`, `vulkan/` includes in `engine/include/engine/graphics/*.hpp`, `engine/include/engine/render`, `engine/src/render` (backend subdirs excepted);
   - no `engine/ecs` or `engine/scene` includes in `engine/src/graphics` / `engine/include/engine/graphics` except resource-facing types;
   - no `engine/render` includes in `engine/src/graphics`;
   - no `.hpp` includes of `glad`/`glfw`/`X11`/`windows.h`/`vulkan` in `platform` public headers.
4. Docs: fix `docs/rhi-*.md` paths `engine/rhi` → `engine/graphics`, `rhi::` → `engine::graphics`; add `docs/render-graph.md`, `docs/scene-graph.md`; ADRs `docs/adr/0001-own-rhi-over-snaprhi.md`, `0002-render-graph-and-passes.md`, `0003-scene-graph-over-ecs.md`, `0004-platform-handles-and-context-ownership.md`. Move `plans/rhi-rendergraph-scenegraph.md` into `docs/` or keep as history.
5. CI matrix: `opengl`/`vulkan` × Linux/Windows configure+build+ctest; noop not needed (no backend).
6. Perf: record frame time + draw calls (step 10 stress scene) on GL and Vulkan; require ≤ baseline + 10%; store in `docs/perf/baseline.md`.

**Verify.** CI green on all matrix entries; boundary gate tests pass; `./build/Catalyst --screenshot` matches golden on both backends.

**Exit criteria.** One render path; no legacy render code; docs and ADRs merged; perf gate in place.

**Rollback.** Tag before deletion; restore from tag if needed.

---

## 3. Cross-cutting verification (run after every step)

```bash
cmake -S . -B build -DCATALYST_RHI_BACKEND=opengl
cmake --build build -j
ctest --test-dir build --output-on-failure
```

Screenshot parity (once step 2 lands):
```bash
./build/Catalyst --screenshot /tmp/check.ppm --frames 3
# compare against tests/golden/<case>.ppm within tolerance
```

Architecture greps (tighten as tracks land):
```bash
# RHI public headers stay backend-neutral
! grep -rn 'glad/\|GLFW/\|X11/\|windows.h\|vulkan/' engine/include/engine/graphics/*.hpp
# graph core stays RHI-free
! grep -rn 'engine/graphics' engine/include/engine/render/graph
# scene graph stays independent of rendering
! grep -rn 'engine/graphics\|engine/render' engine/include/engine/components/{Parent,Children,LocalTransform,WorldTransform,TransformDirty}.hpp engine/include/engine/scene
```

## 4. Risks and mitigations

| Risk | Mitigation |
|---|---|
| Step 1 scope creep (legacy includes scattered) | Do it as one mechanical commit with `grep` assertions in the commit message; don't mix logic changes in. |
| GL context ownership / threading | Platform owns `GLContext`; RHI never creates/destroys it; single-threaded recording until after step 16. |
| Shader packaging differs GL vs Vulkan | Explicit bind-group layout recorded in `ShaderImportResult` at step 4; add SPIR-V in step 15; same layout drives both backends. |
| No shader reflection parser | Use explicit fixed binding tables (set 0 per-frame UBO, set 1 per-draw dynamic UBO + textures) instead of reflection; a reflection pass is a later optimization. |
| Transient aliasing bugs | Unit tests (step 8) + debug mode in `TransientPool` that disables aliasing (`CATALYST_GRAPH_NO_ALIAS=1`). |
| Scene graph vs ECS divergence | `Node` is a view over entities; components are source of truth; serializer round-trip + dirty propagation tests. |
| GL strictness hides Vulkan bugs | `GLCommandList::Transition` stays present even though no-op; boundary tests + validation layers in step 15. |
| API churn while porting passes | Freeze `engine::graphics` public headers after step 7; further changes need an ADR. |
| Perf regression | Goldens + draw-call/frame-time baseline at step 2; gate ≤ 10% at step 16. |
| Windows-only breakage untested locally | Keep OS code isolated in `platform/{linux,win}`; step 14 adds `WIN32` CI build early. |

## 5. Non-goals (defer past step 16)

- Metal / WebGPU / macOS / mobile.
- Multithreaded command recording (`Markers`, parallel encoders, separate transfer queue).
- Compute pipelines, bindless descriptors, ray tracing.
- Full PBR/3D mesh pipeline / shadows.
- Editor render-graph visualizer (erhe has one; add after step 16).
- Full doriax-style native windowing (X11/Win32 window creation replacing GLFW) — only if dropping GLFW becomes a goal.

## 6. Plan mutation protocol

- **Split a step** if it touches > 15 files or exceeds ~2 days (step 3 and step 6 are the likely split points: split shader/pipeline/bindgroups, split light/text).
- **Insert** a step only with an explicit dependency edge and a verification command.
- **Reorder** only within the same dependency level; update the step table and graph together.
- **Skip** a step only if its exit criteria are already met; note it here with the evidence.
- Changes to `engine::graphics` public headers after step 7 need an ADR (step 16 template).
