# RHI implementation plan (OpenGL first, Vulkan/DX12 ready)

Scope: take `engine/graphics` from direct OpenGL calls to a backend-neutral RHI with
one working backend (OpenGL 4.5 core), so a Vulkan backend can be added without
touching call sites. Stops before the render graph; the graph is a separate
document and lands on top of the result of this one.

Reference implementation: `erhe/src/erhe/graphics/erhe_graphics` (MIT). Every
step names the erhe file it derives from. Where this plan departs from erhe,
the reason is stated - the departures are as important as the copies.

---

## 0. How to use this document

Each phase is independently shippable and independently verifiable. Do not
start a phase until the previous phase's verification passes. Phase 0 exists so
that every later phase can be proven to be a pure refactor.

Order is not negotiable for phases 0-4: the resource layer (texture, buffer,
render pass, pipeline) must exist before any existing renderer is ported, or
the port target keeps moving.

| Phase | Content | Result |
|---|---|---|
| 0 | Baseline capture | golden images for 4 render cases |
| 1 | Interface headers | compiles, no implementation |
| 2 | GL backend: device, swapchain, texture, sampler, buffer | resources create and upload |
| 3 | GL backend: render pass, command list | clear + draw a triangle |
| 4 | GL backend: shader stages, pipeline, bind groups | first real pipeline draws |
| 5 | Port `RenderTarget`, `Texture`, `Shader` | resources go through the RHI |
| 6 | Port `SpriteBatch`, `FullscreenQuad`, add ring buffer | scene renders through the RHI |
| 7 | Port `LightRenderer` | lights go through the RHI |
| 8 | Port `TextRenderer` | text goes through the RHI |
| 9 | Port `Renderer` orchestration + game loop | no direct GL outside the backend |
| 10 | Lock-in: CI boundary check, frame pacing | Vulkan can start |

---

## 1. Decisions

These are the decisions that cannot be retrofitted. Each is stated with the erhe
precedent it follows or the reason it departs.

### D1. Backend selection is compile-time, not a runtime factory

erhe: `texture.cpp` starts with

```cpp
#if defined(ERHE_GRAPHICS_API_OPENGL)
# include "erhe_graphics/gl/gl_texture.hpp"
#endif
#if defined(ERHE_GRAPHICS_API_VULKAN)
# include "erhe_graphics/vulkan/vulkan_texture.hpp"
#endif
```

and every backend defines `class Texture_impl final` with the same members. The
public class holds `std::unique_ptr<Texture_impl> m_impl`, so there is no virtual
dispatch, and the backend is chosen by a CMake define.

Adopt this. A runtime factory would require every impl class to be a polymorphic
base with virtual methods, an abstract `Device` with ~20 virtual `Create*`, and
opaque handles instead of RAII. That costs a virtual call per resource operation
and removes compile-time checking of the backend, for the ability to switch
backends without a 30-second rebuild. For a single-engine project that is a bad
trade.

Consequence: `engine/src/rhi/*.cpp` are compiled once per backend, selected by
`CATALYST_RHI_GL` / `CATALYST_RHI_VULKAN`. Two backends in one binary is not
supported and is not needed.

### D2. Resources are owned objects, not handles

erhe: `Device::create_texture(...) -> std::unique_ptr<Texture>`. Follow it.
`std::unique_ptr<rhi::Texture>` everywhere; no `Device::Destroy`, no id tables,
no dangling-handle class of bug. Nodes and renderers hold `rhi::Texture*`.

This supersedes the handle-table sketch in the earlier discussion. It is
strictly less code and it is what erhe actually does.

### D3. No push constants; per-draw uniforms are UBO ranges with dynamic offsets

erhe has no push constants either: it binds `Buffer_target::uniform_buffer` with
an offset/length through `Render_command_encoder::set_buffer`, and generates
shader source per backend (`Shader_stages_create_info::final_source()` emits
uniform blocks, samplers and interface blocks, and on GL rewrites what Vulkan
would declare differently).

Do not port the source generator. catalyst has four hand-written shaders.
Instead write the GLSL once in a form that is valid for both GL 4.5 and Vulkan:

```glsl
layout(std140, binding = 0) uniform Frame {
    mat4 uProjection;
    vec3 uAmbientColor;
};
layout(binding = 1) uniform sampler2D uTexture;
```

Per-draw data is a range of a ring buffer bound as a descriptor with a dynamic
offset:

```cpp
cmd.SetBindGroup(0, frameGroup, {ringOffset});   // 256-byte aligned
```

This maps to `glBindBufferRange`, `vkCmdBindDescriptorSets` with
`pDynamicOffsets`, and D3D12 root CBV with an offset, natively. One GLSL source
set for every backend, zero shader preprocessing.

### D4. Pipeline state is an immutable description

erhe: `state/*.hpp` (`color_blend_state`, `depth_stencil_state`,
`rasterization_state`, `input_assembly_state`, `multisample_state`,
`viewport_state`, `vertex_input_state`) are plain state structs, and
`Render_pipeline_create_info` aggregates them plus render-pass formats.

Adopt the split (Vulkan bakes state into the pipeline object; DX12 into the PSO;
GL applies it at bind). This deletes `GLStateCache` as an abstraction - the GL
backend keeps a small state tracker internally, but the *interface* never has
mutable global state.

Consequence: no `glEnable`/`glBlendFunc`/`glDepthFunc` outside
`engine/src/rhi/gl/`.

### D5. Vertex input is a description, not a VAO

erhe: `Vertex_input_state` + `erhe::dataformat::Vertex_format`, folded into
`Render_pipeline_create_info`. GL-only VAO objects do not survive.

Attributes carry explicit `location`, `bufferBinding`, `format`, `offset`,
`stepRate`. That is `VkVertexInputAttributeDescription` +
`VkVertexInputBindingDescription` field-for-field, `D3D12_INPUT_ELEMENT_DESC`
field-for-field, and `glVertexArrayAttribFormat` + `glVertexArrayBindingDivisor`
on GL.

### D6. Command list is record-then-submit even though GL executes immediately

erhe: `Command_buffer` (submit unit) + `Command_encoder` (record unit), with
`Device::get_command_buffer()` returning this frame's buffer.

One `CommandList` is enough for catalyst (no secondary encoders, no compute).
GL's `BeginRenderPass` binds and clears immediately and `Submit` is a no-op;
Vulkan defers everything to submit. Writing call sites against the Vulkan
semantics from day one is the entire point.

Corollary that affects the test harness: on GL, `Draw` executes at record time;
on Vulkan it executes at `Submit()`. So pixel readback must be
`blit to readback texture -> Submit -> WaitIdle -> read buffer`. Build the
harness that way in phase 0.

### D7. Bind groups are objects, created up front

erhe writes descriptors during command recording (`set_sampled_image`,
`set_buffer`) against per-frame descriptor pools. That works but requires pool
management and per-frame ring of descriptor sets.

catalyst has at most two sets per pipeline: set 0 = frame uniforms, set 1 =
one texture + sampler. So create `BindGroup` objects up front and cache them
(`atlas -> BindGroup`). Fewer moving parts, and descriptor writes never happen
mid-recording - which is the Vulkan-correct shape anyway.

### D8. Explicit render pass description with load/store

erhe: `Render_pass_attachment_descriptor` with `Load_action`
(`Dont_care`/`Clear`/`Load`), `Store_action`, `clear_value`,
`usage_before`/`usage_after`, `layout_before`/`layout_after`. `Render_pass_descriptor`
holds up to 4 color attachments, depth, stencil, dimensions.

Adopt the load/store and dimensions. The usage/layout fields exist only because
erhe hand-manages Vulkan image layouts; catalyst can rely on `CommandList::Transition`
plus dynamic rendering, so they are deferred.

GL implementation: `glClearBufferfv` / `glClearBufferfi` per attachment when
`load == Clear`; `glInvalidateFramebuffer` on `Store == DontCare`.
Vulkan: `loadOp`/`storeOp`. DX12: `ClearRenderTargetView` + no-store is implicit.

---

## 2. Target file layout

```
engine/include/engine/rhi/
  Enums.hpp               BufferUsage, TextureUsage, Format, ResourceState,
                          PrimitiveTopology, IndexFormat, CompareOp,
                          BlendFactor, BlendEquation, CullMode, FrontFace,
                          Filter, AddressMode, ShaderStageFlags, SampleCount
  DeviceInfo.hpp          backend name, limits, uniform buffer alignment
  Device.hpp
  SwapChain.hpp
  Texture.hpp
  Sampler.hpp
  Buffer.hpp
  ShaderStages.hpp
  PipelineState.hpp       ColorBlendState, DepthStencilState, RasterizationState,
                          InputAssemblyState, MultisampleState, VertexInputLayout
  BindGroupLayout.hpp
  BindGroup.hpp
  RenderPass.hpp
  Pipeline.hpp
  CommandList.hpp
  RingBuffer.hpp          RingBuffer, RingBufferRange

engine/src/rhi/
  Device.cpp SwapChain.cpp Texture.cpp Sampler.cpp Buffer.cpp
  ShaderStages.cpp Pipeline.cpp BindGroupLayout.cpp BindGroup.cpp
  RenderPass.cpp CommandList.cpp RingBuffer.cpp
  gl/
    gl_prelude.hpp        GLenum <-> enum mappers, error checking
    gl_device.hpp/.cpp
    gl_swapchain.hpp/.cpp
    gl_texture.hpp/.cpp
    gl_sampler.hpp/.cpp
    gl_buffer.hpp/.cpp
    gl_shader_stages.hpp/.cpp
    gl_pipeline.hpp/.cpp
    gl_bind_group_layout.hpp/.cpp
    gl_bind_group.hpp/.cpp
    gl_render_pass.hpp/.cpp
    gl_command_list.hpp/.cpp

engine/src/graphics/   (high level, built on top of engine/rhi)
  Renderer.cpp, sprite/SpriteBatch.cpp, TextRenderer.cpp,
  lighting/LightRenderer.cpp, pipeline/RenderTarget.cpp, ...
```

Rule: `engine/include/engine/rhi/*.hpp` include no GL, Vulkan or D3D header, and
no `#include <glad/gl.h>` appears outside `engine/src/rhi/gl/`. Phase 10
enforces it.

### 2.1 Starting point: `mini2d` already has this shape

`/home/faza/Projects/personal/cpp/mini2d` (built and verified: 300 frames, zero
GL debug messages) is not a throwaway demo - it is a concrete-GL version of the
interface in section 4. Port it instead of writing phases 2-4 from scratch:

| mini2d | becomes | work |
|---|---|---|
| `src/device.hpp/.cpp` (`Device(Window&)`, `begin_frame`, `end_frame`, `get_frame_index`, `get_capabilities`) | `rhi::Device` + `gl/gl_device` | split public class from `GLDevice`, drop `get_gl_state_cache()` from the public surface |
| `src/device.hpp` (`Swapchain`, `Window`, `Capabilities`) | `rhi::SwapChain`, `DeviceInfo` | add `RequestCapture`/`ReadBackCapture` |
| `src/buffer.hpp/.cpp` | `rhi::Buffer` + `gl/gl_buffer` | add the `BufferUsage` flags |
| `src/texture.cpp`, `src/shader_stages.cpp` | `rhi::Texture`, `rhi::ShaderStages` | add pimpl split |
| `src/render_pass.hpp/.cpp` | `rhi::RenderPass` + `gl/gl_render_pass` | already has load/store actions |
| `src/render_pipeline.hpp/.cpp`, `src/state.hpp` | `rhi::Pipeline` + `PipelineState` | `state.hpp` presets become `ColorBlendState::AlphaBlend()` etc. |
| `src/command_buffer.hpp/.cpp`, `src/render_command_encoder.hpp/.cpp` | `rhi::CommandList` + `gl/gl_command_list` | collapse the buffer/encoder split into one class |
| `src/gl_state_cache.hpp/.cpp` | `gl/gl_command_list` internals | stays, but becomes private to the backend |
| `src/ring_buffer.hpp/.cpp` | `rhi::RingBuffer` | already has `Ring_buffer_range::bytes_written()` / `close()` |
| `src/renderer2d.cpp`, `src/main.cpp` | reference for phase 6/9 | batching and the `--frames`/`--screenshot` loop |

Two differences to resolve while porting:

1. mini2d is concrete GL. The split is mechanical (`#if CATALYST_RHI_GL` +
   `class XxxImpl final` in `src/rhi/gl/`), but it must be done, or the Vulkan
   backend cannot exist.
2. mini2d's ring buffer reclaims space "when the next frame that owns the slice
   begins" rather than per-range after a fence. That is the simpler rule and it
   is correct given one slice per frame in flight - adopt it, and size the
   buffer as `framesInFlight * worstCaseFrameBytes`. `ring_buffer_range` then
   needs no destructor logic at all.

Everything mini2d learned the hard way is already encoded there: the
`normalized` flag, the DSA upload path, the persistent-map flag set, and the
`glCheckNamedFramebufferStatus` check.

### 2.2 Build target: the backend stays inside `engine`

The backend is a source subdirectory of the engine library, not a separate
module, target or top-level directory. That matches erhe exactly: one target
`erhe_graphics` (`src/erhe/graphics/CMakeLists.txt:406`), with the backend's
sources appended conditionally at `CMakeLists.txt:469`:

```cmake
if (ERHE_GRAPHICS_API_OPENGL)
    erhe_target_sources_grouped(          # target_sources + source_group for IDE folders
        ${_target} TREE "${CMAKE_CURRENT_SOURCE_DIR}" FILES
        erhe_graphics/gl/gl_device.cpp
        erhe_graphics/gl/gl_texture.cpp
        ...
    )
endif()
```

catalyst the same way, in `engine/CMakeLists.txt`:

```cmake
option(CATALYST_RHI_BACKEND "RHI backend" "gl")   # gl | vulkan

set(CATALYST_RHI_SOURCES
  src/rhi/Device.cpp src/rhi/SwapChain.cpp src/rhi/Texture.cpp
  src/rhi/Sampler.cpp src/rhi/Buffer.cpp src/rhi/ShaderStages.cpp
  src/rhi/Pipeline.cpp src/rhi/BindGroupLayout.cpp src/rhi/BindGroup.cpp
  src/rhi/RenderPass.cpp src/rhi/CommandList.cpp src/rhi/RingBuffer.cpp
)

if (CATALYST_RHI_BACKEND STREQUAL "gl")
  target_sources(engine PRIVATE
    ${CATALYST_RHI_SOURCES}
    src/rhi/gl/gl_device.cpp
    src/rhi/gl/gl_swapchain.cpp
    ...
  )
  target_compile_definitions(engine PRIVATE CATALYST_RHI_GL)
endif()
```

Why not an outer module or a separate library:

- The public class entry points (`src/rhi/Texture.cpp`) include the backend impl
  header. A separate library would either export those impl headers across a
  target boundary, or need an additional indirection layer that buys nothing.
- A game ships one backend. Cross-target abstraction is cost with no consumer.
- The backend needs engine-internal services (`Logger`, the
  `resources::ImageFormat` mapping). Putting it outside the engine turns those
  into public API.

What *does* need to cross the boundary is the header set, and that is a
directory rule, not a target rule: `engine/include/engine/rhi/` holds no GL,
Vulkan or D3D type; `engine/src/rhi/gl/` does and is never included from
outside `src/rhi/`.

One real leak to fix here: `engine/CMakeLists.txt:159` links `glfw` and `glad`
`PUBLIC`, so everything including `engine` inherits GL headers and the GLFW
prelude. After phase 9 they become `PRIVATE` - `game/` and `tests/` should see
only `engine/rhi` headers. That single `PUBLIC` is what currently makes it
possible to write `#include <glad/gl.h>` anywhere without noticing, and it is
why `BackendGuard.hpp` cannot work as an `#error`.

---

## 3. Phase 0 - baseline capture

No RHI yet. Add dev-only flags so every later phase is provably a refactor.

`engine/src/core/Game.cpp`:

- `--frames N` - exit after N presented frames.
- `--screenshot <path>` - arm the capture before the last frame, read it back
  right after the present, write PPM.
- `--scene <path>` - load a fixed scene so content does not drift.

The readback path must be "blit -> submit -> wait -> read", not
`glReadPixels` at an arbitrary point, because that is the only form that also
works on Vulkan (D6). erhe solves the same problem inside its swapchain with an
arm-then-collect pair (`Swapchain_impl::request_capture` /
`read_back_capture`, see `gl/gl_swapchain.hpp`): capture is requested before the
frame, and the pixels are read just before present. Use that shape on
`SwapChain` from the start - it is two members and it is the only shape that
survives the move to an explicit-present API.

Capture four cases, one per branch of the current `EndFrame` chain:

| case | content | branch exercised |
|---|---|---|
| A | sprites only | `Sprite` + `Blit(SceneColor)` |
| B | lights only | `ClearDepth` + `Light` + `Blit(LightColor)` |
| C | sprites + lights | `Sprite` + `Light` + `Composite` |
| D | empty scene | `EndFrame` warn path |

Store them under `tests/graphics/golden/`. Add `tests/graphics/test_golden.cpp`
that runs each case and diffs with `maxChannelDelta <= 2` (float rounding
differs between drivers; exact match is not a requirement, structural match is).

Verification: `ctest -R golden` passes on unmodified code, four times.

---

## 4. Phase 1 - interface headers

No implementation. This phase is done when the headers compile on their own.

### 4.1 `Enums.hpp`

```cpp
#pragma once
#include <cstdint>

namespace engine::rhi {

enum class Format : std::uint8_t {
  Undefined = 0,
  R8_Unorm,
  RGBA8_Unorm,
  RGBA8_Srgb,
  RGBA16_Float,
  R32_Float,
  D24_Unorm_S8_Uint,
};

enum class BufferUsage : std::uint32_t {
  None        = 0,
  Vertex      = 1u << 0,
  Index       = 1u << 1,
  Uniform     = 1u << 2,
  Storage     = 1u << 3,
  CpuWritable = 1u << 4,   // persistent map
  GpuReadable = 1u << 5,   // readback / copy destination
};
constexpr BufferUsage operator|(BufferUsage a, BufferUsage b) {
  return static_cast<BufferUsage>(static_cast<std::uint32_t>(a) |
                                  static_cast<std::uint32_t>(b));
}

enum class TextureUsage : std::uint32_t {
  None            = 0,
  Sampled         = 1u << 0,
  ColorAttachment = 1u << 1,
  DepthAttachment = 1u << 2,
  CopySource      = 1u << 3,
  CopyDestination = 1u << 4,
};

enum class ResourceState : std::uint8_t {
  Undefined,
  ColorAttachment,
  DepthAttachment,
  ShaderRead,
  CopySource,
  Present,
};

enum class PrimitiveTopology : std::uint8_t { TriangleList, TriangleStrip, LineList };
enum class IndexFormat       : std::uint8_t { UInt16, UInt32 };
enum class CompareOp         : std::uint8_t { Never, Less, Equal, LessEqual, Greater, NotEqual, GreaterEqual, Always };
enum class BlendFactor       : std::uint8_t { Zero, One, SrcAlpha, OneMinusSrcAlpha, DstAlpha, OneMinusDstAlpha };
enum class BlendEquation     : std::uint8_t { Add, Subtract, ReverseSubtract, Min, Max };
enum class CullMode          : std::uint8_t { None, Front, Back };
enum class FrontFace         : std::uint8_t { CounterClockwise, Clockwise };
enum class Filter            : std::uint8_t { Nearest, Linear };
enum class AddressMode       : std::uint8_t { Repeat, MirroredRepeat, ClampToEdge };

enum class ShaderStageFlags : std::uint32_t {
  None     = 0,
  Vertex   = 1u << 0,
  Fragment = 1u << 1,
};

[[nodiscard]] auto FormatIsDepth  (Format format) -> bool;
[[nodiscard]] auto FormatHasStencil(Format format) -> bool;
[[nodiscard]] auto FormatByteSize (Format format) -> std::uint32_t;

} // namespace engine::rhi
```

erhe reference: `erhe_graphics/enums.hpp`, `erhe_dataformat/dataformat.hpp`
(`format_16_vec4_float` is `RGBA16_Float`, `format_d32_sfloat_s8_uint` is
`D24_Unorm_S8_Uint`).

### 4.2 `DeviceInfo.hpp`

```cpp
#pragma once
#include <cstdint>
#include <string_view>

namespace engine::rhi {

class DeviceInfo {
public:
  std::string_view backendName;               // "OpenGL 4.5", "Vulkan 1.3"
  std::uint32_t    uniformBufferAlignment;    // GL: GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT
  std::uint32_t    maxColorAttachments;       // GL: GL_MAX_COLOR_ATTACHMENTS
  std::uint32_t    uniformBufferBindingAlignment;
  bool             supportsBaseInstance;
  bool             supportsDynamicRendering;  // Vulkan
};

} // namespace engine::rhi
```

`uniformBufferAlignment` is what the ring buffer aligns to; on a typical desktop
driver it is 256. Never hardcode 256 - query it (mini2d bug list, pitfall 4).

### 4.3 `Device.hpp`

```cpp
#pragma once
#include "engine/rhi/DeviceInfo.hpp"

#include <cstdint>
#include <memory>

namespace engine::rhi {

class BindGroup;
class BindGroupLayout;
class Buffer;
class CommandList;
class Pipeline;
class RenderPass;
class Sampler;
class ShaderStages;
class SwapChain;
class Texture;

class DeviceCreateInfo {
public:
  void*       nativeWindow{nullptr};   // GLFWwindow*; Vulkan: needed for surface
  std::uint32_t framesInFlight{2};
  bool        vsync{true};
};

class Device {
public:
  static auto Create(const DeviceCreateInfo& createInfo) -> std::unique_ptr<Device>;
  virtual ~Device() = default;

  // Frame lifecycle
  virtual auto BeginFrame() -> bool = 0;
  virtual void EndFrame  () = 0;
  virtual void WaitIdle  () = 0;

  [[nodiscard]] virtual auto FrameIndex    () const -> std::uint64_t = 0;
  [[nodiscard]] virtual auto FramesInFlight() const -> std::uint32_t = 0;
  [[nodiscard]] virtual auto Cmd           () -> CommandList& = 0;
  [[nodiscard]] virtual auto GetSwapChain  () -> SwapChain& = 0;
  [[nodiscard]] virtual auto Info          () const -> const DeviceInfo& = 0;

  // Resource creation
  virtual auto CreateSwapChain      (void* nativeWindow) -> std::unique_ptr<SwapChain> = 0;
  virtual auto CreateTexture        (const class TextureCreateInfo&)        -> std::unique_ptr<Texture> = 0;
  virtual auto CreateSampler        (const class SamplerCreateInfo&)        -> std::unique_ptr<Sampler> = 0;
  virtual auto CreateBuffer         (const class BufferCreateInfo&)         -> std::unique_ptr<Buffer> = 0;
  virtual auto CreateShaderStages   (const class ShaderStagesCreateInfo&)   -> std::unique_ptr<ShaderStages> = 0;
  virtual auto CreateBindGroupLayout(const class BindGroupLayoutCreateInfo&)-> std::unique_ptr<BindGroupLayout> = 0;
  virtual auto CreateBindGroup      (const class BindGroupCreateInfo&)      -> std::unique_ptr<BindGroup> = 0;
  virtual auto CreatePipeline       (const class PipelineCreateInfo&)       -> std::unique_ptr<Pipeline> = 0;
  virtual auto CreateRenderPass     (const class RenderPassDescription&)    -> std::unique_ptr<RenderPass> = 0;

protected:
  Device() = default;
};

} // namespace engine::rhi
```

Note: `Device` itself stays virtual - there is exactly one per process, so a
vtable indirection per `Create*` call (a handful per resize) costs nothing. The
per-object hot paths (`Texture`, `Buffer`, `Pipeline`) are pimpl, non-virtual,
per D1.

erhe reference: `erhe_graphics/device.hpp` (`begin_frame`, `end_frame`,
`get_frame_index`, `create_*`, `wait_idle`). erhe's `Device` is far larger;
everything about surfaces, XR, thermal state, GPU timers and memory budgets is
out of scope.

### 4.4 `SwapChain.hpp`

```cpp
#pragma once
#include "engine/rhi/Enums.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace engine::rhi {
class Texture;

class SwapChain {
public:
  virtual ~SwapChain() = default;
  virtual void  Resize(std::uint32_t width, std::uint32_t height) = 0;
  virtual void  Present() = 0;
  [[nodiscard]] virtual auto CurrentTexture() -> Texture* = 0;
  [[nodiscard]] virtual auto Width () const -> std::uint32_t = 0;
  [[nodiscard]] virtual auto Height() const -> std::uint32_t = 0;
  [[nodiscard]] virtual auto ColorFormat() const -> Format = 0;

  // Screenshot capture: arm before the frame, collect after Present.
  virtual void RequestCapture() = 0;
  virtual auto ReadBackCapture(std::uint32_t& outWidth, std::uint32_t& outHeight,
                               std::vector<std::byte>& outRgba8) -> bool = 0;
};

} // namespace engine::rhi
```

erhe reference: `erhe_graphics/swapchain.hpp`. erhe's `Swapchain` is thinner
because `Device::begin_frame` owns acquisition; the same split is used here -
`Device::BeginFrame` acquires, `SwapChain::Present` presents, and
`CurrentTexture` is only valid between them.

### 4.5 `Texture.hpp`, `Sampler.hpp`, `Buffer.hpp`

```cpp
#pragma once
#include "engine/rhi/Enums.hpp"
#include <cstdint>
#include <memory>

namespace engine::rhi {

class Device;
class TextureImpl;

class TextureCreateInfo {
public:
  Format        format    {Format::RGBA8_Unorm};
  std::uint32_t width     {1};
  std::uint32_t height    {1};
  TextureUsage  usage     {TextureUsage::Sampled};
  bool          mipmaps   {false};
  std::uint32_t sampleCount{1};
  const char*   debugName {nullptr};
};

class Texture {
public:
  Texture(Device& device, const TextureCreateInfo& createInfo);
  ~Texture();
  Texture(const Texture&) = delete;
  Texture& operator=(const Texture&) = delete;

  void SetData(const void* data, std::uint32_t size, std::uint32_t level = 0);
  void GenerateMipmaps();

  [[nodiscard]] auto Width    () const -> std::uint32_t;
  [[nodiscard]] auto Height   () const -> std::uint32_t;
  [[nodiscard]] auto GetFormat() const -> Format;
  [[nodiscard]] auto GetImpl  () -> TextureImpl&;

private:
  std::unique_ptr<TextureImpl> m_impl;
};
```

`Sampler`: `Filter minFilter, magFilter; AddressMode wrapU, wrapV; Filter mipmapMode; float maxAnisotropy = 1.0f;`

`Buffer`:

```cpp
class BufferCreateInfo {
public:
  std::size_t capacity{0};
  BufferUsage usage{BufferUsage::None};
  const void* initData{nullptr};
  const char* debugName{nullptr};
};

class Buffer {
public:
  Buffer(Device& device, const BufferCreateInfo& createInfo);
  ~Buffer();
  Buffer(const Buffer&) = delete;
  Buffer& operator=(const Buffer&) = delete;

  void SetData(std::size_t offset, std::size_t size, const void* data);

  // Persistent-mapped path: valid when usage has CpuWritable.
  [[nodiscard]] auto Map  () -> std::span<std::byte>;
  void Flush(std::size_t offset, std::size_t size);

  [[nodiscard]] auto Capacity() const -> std::size_t;
  [[nodiscard]] auto GetImpl () -> BufferImpl&;

private:
  std::unique_ptr<BufferImpl> m_impl;
};
```

erhe reference: `erhe_graphics/texture.hpp` (`Texture_create_info` with
`pixelformat`, `width`, `height`, `use_mipmaps`, `sample_count`),
`erhe_graphics/buffer.hpp` (`Buffer_create_info` with `capacity_byte_count`,
`usage`, `init_data`, `upload_sub_data`, `map_bytes`, `flush_bytes`),
`erhe_graphics/sampler.hpp` (`Sampler_create_info`).

Deviation: erhe's `Texture` inherits `erhe::Item` and carries property-system
metadata, memory accounting and views. catalyst needs none of that yet; keep
`Texture` POD-simple and add accounting when there is a memory budget to report.

### 4.6 `ShaderStages.hpp`

```cpp
#pragma once
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace engine::rhi {
class Device;
class ShaderStagesImpl;

enum class ShaderStage { Vertex, Fragment };

class ShaderStageSource {
public:
  ShaderStage                stage{ShaderStage::Vertex};
  std::string                path;          // .glsl source path
  std::string                entryPoint{"main"};
};

class ShaderStagesCreateInfo {
public:
  std::string                   name;
  std::vector<ShaderStageSource> stages;
  std::vector<std::pair<std::string, std::string>> defines;  // empty in phase 4
};

class ShaderStages {
public:
  ShaderStages(Device& device, const ShaderStagesCreateInfo& createInfo);
  ~ShaderStages();
  ShaderStages(const ShaderStages&) = delete;
  ShaderStages& operator=(const ShaderStages&) = delete;

  [[nodiscard]] auto Name() const -> const std::string&;
  [[nodiscard]] auto GetImpl() -> ShaderStagesImpl&;

private:
  std::unique_ptr<ShaderStagesImpl> m_impl;
};
```

erhe reference: `erhe_graphics/shader_stages.hpp`,
`shader_stages_create_info.cpp` (the `#version`/preamble/defines prepend, and
the GLSL -> SPIR-V path in `glsl_to_spirv.cpp`). Phase 4 only compiles GLSL for
GL; the Vulkan backend will add `glslangValidator`/`glslang` here, and the
interface does not change.

### 4.7 `PipelineState.hpp`

```cpp
#pragma once
#include "engine/rhi/Enums.hpp"
#include <cstdint>
#include <vector>

namespace engine::rhi {

class BlendStateComponent {
public:
  BlendEquation equation{BlendEquation::Add};
  BlendFactor   source     {BlendFactor::One};
  BlendFactor   destination{BlendFactor::Zero};
};

class ColorBlendState {
public:
  bool                 enabled{false};
  BlendStateComponent  rgb{};
  BlendStateComponent  alpha{};
  bool                 writeR{true}, writeG{true}, writeB{true}, writeA{true};

  static auto AlphaBlend() -> ColorBlendState;   // SRC_ALPHA / ONE_MINUS_SRC_ALPHA
  static auto Disabled  () -> ColorBlendState;
};

class DepthStencilState {
public:
  bool                depthTest {false};
  bool                depthWrite{true};
  CompareOp           depthCompare{CompareOp::Less};
  bool                stencilTest{false};
  static auto TestDisabled() -> DepthStencilState;
  static auto TestEnabled () -> DepthStencilState;
};

class RasterizationState {
public:
  CullMode  cullMode {CullMode::None};
  FrontFace frontFace{FrontFace::CounterClockwise};
  bool      scissorTest{false};
};

class InputAssemblyState {
public:
  PrimitiveTopology topology{PrimitiveTopology::TriangleList};
};

class MultisampleState {
public:
  std::uint32_t sampleCount{1};
};

enum class VertexFormat : std::uint8_t {
  Float, Float2, Float3, Float4, UByte4_Unorm, UShort2, UShort4,
};

class VertexAttribute {
public:
  std::uint32_t location     {0};
  std::uint32_t bufferBinding{0};
  VertexFormat  format       {VertexFormat::Float};
  std::uint32_t offset       {0};
  std::uint32_t stepRate     {0};   // 0 = per vertex, 1 = per instance
};

class VertexInputLayout {
public:
  std::vector<VertexAttribute> attributes;
  std::vector<std::uint32_t>   strides;   // indexed by bufferBinding
};

} // namespace engine::rhi
```

erhe reference: `erhe_graphics/state/color_blend_state.hpp` (including the
`color_blend_alpha` / `color_blend_premultiplied` static presets - note it
already separates rgb and alpha, keep that), `state/depth_stencil_state.hpp`
(`depth_test_enabled_stencil_test_disabled(...)`; drop the reverse-depth
variants, catalyst does not use reverse-Z),
`state/rasterization_state.hpp`, `state/input_assembly_state.hpp`,
`state/multisample_state.hpp`, `state/vertex_input_state.hpp`.

### 4.8 `Pipeline.hpp`

```cpp
#pragma once
#include "engine/rhi/Enums.hpp"
#include "engine/rhi/PipelineState.hpp"

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace engine::rhi {
class BindGroupLayout;
class Device;
class PipelineImpl;
class ShaderStages;

class PipelineCreateInfo {
public:
  std::string                 name;
  const ShaderStages*         shaderStages{nullptr};
  VertexInputLayout           vertexInput;
  std::vector<const BindGroupLayout*> bindGroupLayouts;   // index = set index

  ColorBlendState       colorBlend;
  DepthStencilState     depthStencil;
  RasterizationState    rasterization;
  InputAssemblyState    inputAssembly;
  MultisampleState      multisample;

  // Render pass compatibility (Vulkan requires an exact match)
  std::vector<Format>   colorAttachmentFormats;
  Format                depthAttachmentFormat{Format::Undefined};
  std::uint32_t         sampleCount{1};
};

class Pipeline {
public:
  Pipeline(Device& device, const PipelineCreateInfo& createInfo);
  ~Pipeline();
  Pipeline(const Pipeline&) = delete;
  Pipeline& operator=(const Pipeline&) = delete;

  [[nodiscard]] auto Name   () const -> const std::string&;
  [[nodiscard]] auto GetImpl() -> PipelineImpl&;

private:
  std::unique_ptr<PipelineImpl> m_impl;
};
```

erhe reference: `erhe_graphics/render_pipeline.hpp`
(`Base_render_pipeline_create_info` holds exactly these state structs;
`Render_pipeline_create_info` adds `shader_stages`, `vertex_input`,
`color_attachment_formats`, `depth_attachment_format`, `sample_count`).
erhe's `Base_render_pipeline` lazily creates format variants - catalyst creates
pipelines eagerly per render target, which is simpler because there are three
targets.

### 4.9 `BindGroupLayout.hpp`, `BindGroup.hpp`

```cpp
#pragma once
#include "engine/rhi/Enums.hpp"
#include <cstdint>
#include <memory>
#include <vector>

namespace engine::rhi {
class Device;
class BindGroupLayoutImpl;

enum class BindingType : std::uint8_t {
  UniformBuffer,
  StorageBuffer,
  SampledImage,
};

class BindGroupLayoutBinding {
public:
  std::uint32_t    binding{0};
  BindingType      type   {BindingType::UniformBuffer};
  ShaderStageFlags stages{ShaderStageFlags::None};
  bool             dynamicOffset{false};
};

class BindGroupLayoutCreateInfo {
public:
  std::vector<BindGroupLayoutBinding> bindings;
  const char* debugName{nullptr};
};

class BindGroupLayout {
public:
  BindGroupLayout(Device& device, const BindGroupLayoutCreateInfo& createInfo);
  ~BindGroupLayout();
  BindGroupLayout(const BindGroupLayout&) = delete;
  BindGroupLayout& operator=(const BindGroupLayout&) = delete;

  [[nodiscard]] auto GetImpl() -> BindGroupLayoutImpl&;

private:
  std::unique_ptr<BindGroupLayoutImpl> m_impl;
};
```

```cpp
namespace engine::rhi {
class BindGroupImpl;
class Buffer;
class Sampler;
class Texture;

class BindGroupEntry {
public:
  std::uint32_t binding{0};
  const Buffer*  buffer {nullptr};      // UniformBuffer / StorageBuffer
  std::size_t    offset {0};
  std::size_t    size   {0};
  const Texture* texture{nullptr};      // SampledImage
  const Sampler* sampler{nullptr};
};

class BindGroupCreateInfo {
public:
  const BindGroupLayout*        layout{nullptr};
  std::vector<BindGroupEntry>   entries;
  const char*                   debugName{nullptr};
};

class BindGroup {
public:
  BindGroup(Device& device, const BindGroupCreateInfo& createInfo);
  ~BindGroup();
  BindGroup(const BindGroup&) = delete;
  BindGroup& operator=(const BindGroup&) = delete;

  [[nodiscard]] auto GetImpl() -> BindGroupImpl&;

private:
  std::unique_ptr<BindGroupImpl> m_impl;
};
}
```

erhe reference: `erhe_graphics/bind_group_layout.hpp` (`Binding_type`,
`Bind_group_layout_binding` with `binding_point`, `type`, `stage_flags`).
Deviation: erhe also carries `name`, `glsl_type`, `sampler_aspect`,
`is_texture_heap` because its `Shader_stages_create_info` generates the GLSL
declarations from the layout. catalyst writes declarations by hand (D3), so
those fields are not needed. Add them only if the preamble generator is added.

### 4.10 `RenderPass.hpp`

```cpp
#pragma once
#include "engine/rhi/Enums.hpp"
#include <array>
#include <cstdint>
#include <memory>
#include <vector>

namespace engine::rhi {
class Device;
class RenderPassImpl;
class Texture;

enum class LoadAction  : std::uint8_t { DontCare, Clear, Load };
enum class StoreAction : std::uint8_t { DontCare, Store };

class ColorAttachment {
public:
  const Texture*  texture{nullptr};    // nullptr = swapchain image
  LoadAction      load   {LoadAction::Clear};
  StoreAction     store  {StoreAction::Store};
  std::array<double, 4> clearValue{0.0, 0.0, 0.0, 0.0};
};

class DepthAttachment {
public:
  const Texture* texture{nullptr};
  LoadAction     load{LoadAction::DontCare};
  StoreAction    store{StoreAction::DontCare};
  double         clearDepth{1.0};
  std::uint8_t   clearStencil{0};
};

class RenderPassDescription {
public:
  std::vector<ColorAttachment> colors;
  DepthAttachment              depth;
  std::uint32_t                x{0}, y{0};
  std::uint32_t                width{0}, height{0};
  const char*                  debugName{nullptr};
};

class RenderPass {
public:
  RenderPass(Device& device, const RenderPassDescription& description);
  ~RenderPass();
  RenderPass(const RenderPass&) = delete;
  RenderPass& operator=(const RenderPass&) = delete;

  [[nodiscard]] auto Description() const -> const RenderPassDescription&;
  [[nodiscard]] auto GetImpl    () -> RenderPassImpl&;

private:
  std::unique_ptr<RenderPassImpl> m_impl;
};
}
```

erhe reference: `erhe_graphics/render_pass.hpp`
(`Render_pass_attachment_descriptor`, `Render_pass_descriptor`,
`Load_action`, `Store_action`). The `usage_before`/`usage_after` and
`layout_before`/`layout_after` fields are omitted; `CommandList::Transition`
covers them.

### 4.11 `CommandList.hpp`

```cpp
#pragma once
#include "engine/rhi/Enums.hpp"
#include <cstdint>
#include <span>

namespace engine::rhi {
class BindGroup;
class Buffer;
class Pipeline;
class RenderPass;
class Texture;

class CommandList {
public:
  virtual ~CommandList() = default;

  virtual void BeginRenderPass(const RenderPass& pass) = 0;
  virtual void EndRenderPass  () = 0;

  virtual void SetPipeline (const Pipeline& pipeline) = 0;
  virtual void SetBindGroup(std::uint32_t set, const BindGroup& group,
                            std::span<const std::uint32_t> dynamicOffsets = {}) = 0;

  virtual void SetVertexBuffer(std::uint32_t binding, const Buffer& buffer,
                               std::uint64_t offset = 0) = 0;
  virtual void SetIndexBuffer (const Buffer& buffer, IndexFormat format,
                               std::uint64_t offset = 0) = 0;

  virtual void SetViewport(std::uint32_t x, std::uint32_t y,
                           std::uint32_t width, std::uint32_t height) = 0;
  virtual void SetScissor (std::int32_t x, std::int32_t y,
                           std::uint32_t width, std::uint32_t height) = 0;

  virtual void Draw(std::uint32_t vertexCount, std::uint32_t firstVertex = 0) = 0;
  virtual void DrawIndexed(std::uint32_t indexCount,
                           std::uint32_t firstIndex = 0,
                           std::int32_t  vertexOffset = 0,
                           std::uint32_t instanceCount = 1,
                           std::uint32_t firstInstance = 0) = 0;

  virtual void Transition(Texture& texture, ResourceState before,
                          ResourceState after) = 0;
};
}
```

erhe reference: `erhe_graphics/render_command_encoder.hpp`
(`set_render_pipeline`, `set_bind_group_layout`, `set_buffer`,
`set_vertex_buffer`, `set_index_buffer`, `set_viewport_rect`,
`set_scissor_rect`, `draw_primitives`, `draw_indexed_primitives`).

Deviation: erhe's `draw_indexed_primitives` has no `first_instance` parameter
(instance offsets are expressed with `set_buffer` offsets instead). Keep
`firstInstance` here: GL 4.5, Vulkan and DX12 all support it natively, and it
removes one rebind per batch group (D6, phase 6).

### 4.12 `RingBuffer.hpp`

```cpp
#pragma once
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>

namespace engine::rhi {
class Buffer;
class Device;

class RingBufferCreateInfo {
public:
  std::size_t size{4u * 1024u * 1024u};
  const char* debugName{nullptr};
};

class RingBufferRange {
public:
  RingBufferRange() = default;
  RingBufferRange(const RingBufferRange&) = delete;
  RingBufferRange& operator=(const RingBufferRange&) = delete;
  RingBufferRange(RingBufferRange&& other) noexcept;
  ~RingBufferRange();

  [[nodiscard]] auto Span () const -> std::span<std::byte>;
  [[nodiscard]] auto Offset() const -> std::size_t;   // byte offset in the buffer
  void Release();

private:
  friend class RingBuffer;
  class Impl;
  std::unique_ptr<Impl> m_impl;
};

class RingBuffer {
public:
  RingBuffer(Device& device, const RingBufferCreateInfo& createInfo);
  ~RingBuffer();

  [[nodiscard]] auto Acquire(std::size_t size, std::size_t alignment) -> RingBufferRange;
  [[nodiscard]] auto GetBuffer() -> Buffer&;
  [[nodiscard]] auto Capacity () const -> std::size_t;

  // Called once per completed frame with the frame index that just finished.
  void OnFrameCompleted(std::uint64_t frameIndex);

private:
  class Impl;
  std::unique_ptr<Impl> m_impl;
};
}
```

erhe reference: `erhe_graphics/ring_buffer.hpp`, `ring_buffer_range.hpp`,
`ring_buffer_client.hpp`, and `erhe_circular_ring_buffer`. erhe's version is
thread-safe and has a CPU shadow for readback; catalyst's is single-threaded
and write-only, which is the same algorithm with the mutex and the pending-read
list removed.

A working reference implementation of the simpler form, including the fence
reuse rule, already exists in `mini2d/src/ring_buffer.cpp`.

Verification of phase 1: a standalone TU that includes every header compiles
with `-Wall -Wextra` and no GL include path. Add as a CMake target
`rhi_headers_check`.

---

## 5. Phase 2 - GL backend: device, swapchain, resources

Much of this phase exists as working code in `mini2d` (2.1). The sections below
state the target and the differences from that lab; port, do not re-derive.

### 5.1 The dispatch pattern

Every public `.cpp`:

```cpp
// engine/src/rhi/Texture.cpp
#include "engine/rhi/Texture.hpp"

#if defined(CATALYST_RHI_GL)
#  include "engine/rhi/gl/gl_texture.hpp"
#elif defined(CATALYST_RHI_VULKAN)
#  include "engine/rhi/vulkan/vulkan_texture.hpp"
#else
#  error "No RHI backend selected"
#endif

#include "engine/rhi/Device.hpp"

namespace engine::rhi {

Texture::Texture(Device& device, const TextureCreateInfo& createInfo)
    : m_impl{std::make_unique<TextureImpl>(device, createInfo)} {}

Texture::~Texture() = default;

void Texture::SetData(const void* data, std::uint32_t size, std::uint32_t level) {
  m_impl->SetData(data, size, level);
}

} // namespace engine::rhi
```

`engine/src/rhi/gl/gl_texture.hpp` declares `class TextureImpl final` with the
members the entry point calls. Nothing else in the codebase sees it.

### 5.2 `GL_device`

erhe reference: `gl/gl_device.cpp`, `gl/gl_device.hpp`, `gl/gl_binding_state.cpp`,
`gl/gl_objects.cpp`, `gl/gl_helpers.cpp`, `gl/gl_context_index.cpp`.

```cpp
class GLDevice final : public Device {
public:
  explicit GLDevice(const DeviceCreateInfo& createInfo);
  ~GLDevice() override;

  auto BeginFrame() -> bool override;   // fence wait for frame - (N-1)
  void EndFrame  () override;           // swap buffers
  void WaitIdle  () override;           // glFinish
  auto FrameIndex() const -> std::uint64_t override { return m_frameIndex; }
  auto FramesInFlight() const -> std::uint32_t override { return m_framesInFlight; }
  auto Cmd() -> CommandList& override { return *m_commandList; }
  auto GetSwapChain() -> SwapChain& override { return *m_swapChain; }
  auto Info() const -> const DeviceInfo& override { return m_info; }
  // ... Create* ...

private:
  std::uint64_t m_frameIndex{0};
  std::uint32_t m_framesInFlight{2};
  DeviceInfo    m_info;
  std::unique_ptr<GLCommandList> m_commandList;
  std::unique_ptr<SwapChain>     m_swapChain;
  std::array<GLsync, 3>          m_frameFences{};
};
```

`GLDevice` does **not** create the GL context. The window already did
(`Window.cpp` sets 4.5 core + `glfwMakeContextCurrent`, then loads glad). Two
options:

- (a) keep `Window` owning context creation, `GLDevice` verifies a context is
  current and queries `DeviceInfo`. Minimal change, keeps platform code free of
  RHI.
- (b) move context creation into `GLDevice` via `DeviceCreateInfo::nativeWindow`.

Choose (a) for phase 2 and revisit in phase 10. Vulkan will need (b) because
surface creation needs the window handle, so the interface already carries
`nativeWindow` - but GL can ignore it. That is the point of the abstraction:
the GL backend leaks a dependency it does not need rather than blocking the
Vulkan one.

`DeviceInfo` population (all from `glGetIntegerv` / `glGetFloatv`):
`GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT`, `GL_MAX_COLOR_ATTACHMENTS`,
`GL_VERSION`. `supportsBaseInstance = true` on 4.5. `supportsDynamicRendering = false`.

Log it once at info level. When something looks wrong three phases later, this
line is what identifies the driver.

### 5.3 `GL_swapchain`

erhe reference: `gl/gl_swapchain.cpp`, `gl/gl_swapchain.hpp`. erhe's
`Swapchain_impl` carries `wait_frame`, `begin_frame`, `end_frame`, `present`,
and - relevant to phase 0 - an arm-then-collect capture protocol
(`request_capture` then `read_back_capture` at present time). Follow the same
split: the `SwapChain` presents, `Device::BeginFrame` acquires. catalyst needs
the same class on GL, so:

```cpp
class GLSwapChain final : public SwapChain {
public:
  explicit GLSwapChain(GLDevice& device, void* nativeWindow);
  void Resize(std::uint32_t width, std::uint32_t height) override;
  void Present() override;                    // glfwSwapBuffers
  auto CurrentTexture() -> Texture* override; // nullptr: means "default framebuffer"
  auto ColorFormat() const -> Format override { return Format::RGBA8_Unorm; }
  // ...
};
```

`CurrentTexture()` returning `nullptr` is the documented encoding for "the
swapchain image", matching `ColorAttachment::texture == nullptr` in D8. The GL
render pass then binds FBO 0; Vulkan substitutes the acquired image's view.

This is the one place the GL backend is *not* a real texture, and it must be
documented in the header, because a Vulkan backend that returns a real
`Texture*` would silently change behaviour if a call site assumed `nullptr`
means "present".

### 5.4 `GL_texture`

erhe reference: `gl/gl_texture.cpp`, `gl/gl_texture.hpp`.

```cpp
class TextureImpl final {
public:
  TextureImpl(Device& device, const TextureCreateInfo& createInfo);
  ~TextureImpl();
  TextureImpl(const TextureImpl&) = delete;
  TextureImpl& operator=(const TextureImpl&) = delete;

  void SetData(const void* data, std::uint32_t size, std::uint32_t level);
  void GenerateMipmaps();

  std::uint32_t Width() const  { return m_width; }
  std::uint32_t Height() const { return m_height; }
  Format        GetFormat() const { return m_format; }

  // Backend-internal accessors, used only inside engine/src/rhi/gl
  std::uint32_t GlName() const { return m_name; }
  GLenum        GlTarget() const { return m_target; }

private:
  std::uint32_t m_name{0};
  GLenum        m_target{GL_TEXTURE_2D};
  Format        m_format{Format::RGBA8_Unorm};
  std::uint32_t m_width{0}, m_height{0};
  std::uint32_t m_levels{1};
};
```

Use DSA throughout (`glCreateTextures`, `glTextureStorage2D`,
`glTextureSubImage2D`, `glTextureParameteri`, `glGenerateTextureMipmap`). DSA
maps one-to-one onto the Vulkan object model and removes the "bind, upload,
unbind, restore" state churn that a non-DSA uploader needs.

Format mapping:

| `Format` | GL internal | GL external | type |
|---|---|---|---|
| `R8_Unorm` | `GL_R8` | `GL_RED` | `GL_UNSIGNED_BYTE` |
| `RGBA8_Unorm` | `GL_RGBA8` | `GL_RGBA` | `GL_UNSIGNED_BYTE` |
| `RGBA8_Srgb` | `GL_SRGB8_ALPHA8` | `GL_RGBA` | `GL_UNSIGNED_BYTE` |
| `RGBA16_Float` | `GL_RGBA16F` | `GL_RGBA` | `GL_HALF_FLOAT` / `GL_FLOAT` |
| `R32_Float` | `GL_R32F` | `GL_RED` | `GL_FLOAT` |
| `D24_Unorm_S8_Uint` | `GL_DEPTH24_STENCIL8` | `GL_DEPTH_STENCIL` | `GL_UNSIGNED_INT_24_8` |

Mipmaps: allocate `m_levels = mipmaps ? 1 + floor(log2(max(w,h))) : 1` with
`glTextureStorage2D`, then upload level 0 and `glGenerateTextureMipmap`. A
storage-allocated texture cannot be respecified by `glTexImage2D`, so the level
count must be right at creation.

### 5.5 `GL_sampler`, `GL_buffer`

erhe reference: `gl/gl_sampler.cpp`, `gl/gl_buffer.cpp`.

Sampler maps directly (`GL_TEXTURE_MIN_FILTER` / `MAG_FILTER` /
`WRAP_S` / `WRAP_T` / `GL_TEXTURE_MAX_ANISOTROPY_EXT`).

Buffer, three shapes:

- `Vertex` / `Index` static: `glNamedBufferData` with `GL_STATIC_DRAW`.
- `Uniform` / `Storage`: `glNamedBufferData` with `GL_DYNAMIC_DRAW`.
- `CpuWritable`: `glNamedBufferStorage` with
  `GL_MAP_WRITE_BIT | GL_MAP_PERSISTENT_BIT | GL_MAP_COHERENT_BIT` and
  **without** `GL_DYNAMIC_STORAGE_BIT`; a persistent map forbids `glBufferSubData`
  (GL_INVALID_OPERATION) so `SetData` must assert `usage & CpuWritable` is false
  or fall back to the mapped span.

`Map()` calls `glMapNamedBufferRange(name, 0, capacity, GL_MAP_WRITE_BIT |
GL_MAP_PERSISTENT_BIT | GL_MAP_COHERENT_BIT)` **once** in the constructor and
caches the pointer. Coherent mapping means no explicit
`glFlushMappedNamedBufferRange` is needed on flush; keep `Flush()` as a no-op
with a comment saying why.

`RingBuffer` (phase 6) stores its `Buffer` with `CpuWritable` and writes into
`Map()`; every other buffer uses `SetData`.

Verification of phase 2: a temporary `--rhi-smoke` flag that creates a 256x256
`RGBA8` texture from a generated checkerboard, a sampler, a 1 KiB buffer,
uploads known bytes, reads them back with `glGetNamedBufferSubData`, and logs
both. Delete the flag in phase 5 when the real path exists. It catches the
whole class of "created but never allocated" bugs at the earliest point.

---

## 6. Phase 3 - GL backend: render pass, command list

### 6.1 `GL_render_pass`

erhe reference: `gl/gl_render_pass.cpp`.

```cpp
class RenderPassImpl final {
public:
  RenderPassImpl(Device& device, const RenderPassDescription& description);

  void Begin(CommandList& commandList) const;   // bind FBO, set viewport, clear
  void End  (CommandList& commandList) const;   // invalidate DontCare attachments

  const RenderPassDescription& Description() const { return m_description; }
  std::uint32_t Fbo() const { return m_fbo; }

private:
  RenderPassDescription m_description;
  std::uint32_t         m_fbo{0};
  std::uint32_t         m_depthRenderbuffer{0};
  bool                  m_depthIsRenderbuffer{false};
};
```

Construction:

1. `glCreateFramebuffers`.
2. For each color attachment: `glNamedFramebufferTexture(fbo, GL_COLOR_ATTACHMENT0+i, tex->GlName(), 0)`
   when `texture != nullptr`; nothing when `nullptr` (FBO 0 path).
3. Depth: attach the texture when it has `DepthAttachment` usage; if the render
   pass only clears depth, a renderbuffer is cheaper - and, importantly, a
   depth-only pass over `m_sceneRT` must attach the *same* `m_sceneRT` depth
   texture, not a separate one, or `Light` reads a stale depth.
4. `glCheckNamedFramebufferStatus`; on `!= GL_FRAMEBUFFER_COMPLETE`, log the
   numeric status and abort. A silently incomplete FBO renders black with no
   error later, which is the single most expensive bug class in this phase.

`Begin` performs the clears, not the caller:

```cpp
void RenderPassImpl::Begin(CommandList& commandList) const {
  glBindFramebuffer(GL_FRAMEBUFFER, m_fbo);
  glViewport(d.x, d.y, d.width, d.height);
  for (std::size_t i = 0; i < d.colors.size(); ++i) {
    const ColorAttachment& a = d.colors[i];
    if (a.load != LoadAction::Clear) continue;
    glClearBufferfv(GL_COLOR, static_cast<GLint>(i), a.clearValue.data());
  }
  if (d.depth.texture != nullptr && d.depth.load == LoadAction::Clear) {
    glClearBufferfi(GL_DEPTH_STENCIL, 0,
                    static_cast<GLfloat>(d.depth.clearDepth),
                    static_cast<GLint>(d.depth.clearStencil));
  }
}
```

Note `glClearBufferfv` rather than `glClearColor` + `glClear`: it clears one
attachment at a time, needs no global clear-color state, and matches
`loadOp = Clear` per attachment. It also removes the `glClearColor` calls
currently scattered through `Renderer::ExecuteSprite/ExecuteLight/ExecuteBlit`.

`End` calls `glInvalidateFramebuffer` for attachments with
`StoreAction::DontCare`. catalyst's `m_lightRT` is consumed by `Composite`, so it
stays `Store`; the option exists for later.

### 6.2 `GL_command_list`

erhe reference: `gl/gl_render_command_encoder.cpp`, `gl/gl_binding_state.cpp`.
The state tracker lives here rather than in a separate `GLStateCache` - it is
per command list, and the pipeline description is the only thing that writes it.

```cpp
class GLCommandList final : public CommandList {
public:
  explicit GLCommandList(GLDevice& device);

  void BeginRenderPass(const RenderPass& pass) override;
  void EndRenderPass() override;
  void SetPipeline(const Pipeline& pipeline) override;
  void SetBindGroup(std::uint32_t set, const BindGroup& group,
                    std::span<const std::uint32_t> dynamicOffsets) override;
  void SetVertexBuffer(std::uint32_t binding, const Buffer& buffer,
                       std::uint64_t offset) override;
  void SetIndexBuffer(const Buffer& buffer, IndexFormat format,
                      std::uint64_t offset) override;
  void SetViewport(...) override;
  void SetScissor (...) override;
  void Draw(...) override;
  void DrawIndexed(...) override;
  void Transition(Texture&, ResourceState, ResourceState) override { /* no-op */ }
  void Reset();   // called by Device::BeginFrame

private:
  struct State {
    std::uint32_t  pipeline{0};
    std::uint32_t  vao{0};
    std::uint32_t  indexBuffer{0};
    IndexFormat    indexFormat{IndexFormat::UInt32};
    std::uint32_t  boundTextures[8]{};
    std::uint32_t  boundSamplers[8]{};
  };
  State m_state{};
};
```

`SetPipeline` applies every field of the description once (program, blend,
depth, cull, polygon mode, and the VAO belonging to the pipeline - lazily
created per pipeline on first bind and cached inside `PipelineImpl`). Because
the state is described completely by the pipeline, `SetPipeline` never needs to
diff against a previous pipeline for correctness, only for speed; diffing is an
optimization added in phase 10 if profiling asks for it.

`Transition` is deliberately a named no-op with a comment: GL orders
framebuffer writes and texture reads within one context, so no barrier is
needed. The call exists so the render graph can emit the same sequence on every
backend.

`DrawIndexed` maps to `glDrawElementsInstancedBaseInstance`, which is why
`firstInstance` is in the interface (D6).

Verification of phase 3: a temporary `--rhi-clear` flag that creates one
`RenderPass` over a fresh `RGBA16_Float` texture with a magenta clear and one
over the backbuffer with a dark clear, then does a fullscreen-triangle draw with
an inline shader, all through the RHI. Screenshot must show the dark clear and
the triangle. This is the first point where a broken FBO, a wrong viewport or a
missing VAO is visible.

---

## 7. Phase 4 - GL backend: shader stages, pipeline, bind groups

### 7.1 `GL_shader_stages`

erhe reference: `gl/gl_shader_stages.cpp`, `glsl_to_spirv.cpp` (the Vulkan half;
not needed yet), `shader_stages_create_info.cpp` (the source assembly).

```cpp
class ShaderStagesImpl final {
public:
  ShaderStagesImpl(Device& device, const ShaderStagesCreateInfo& createInfo);
  ~ShaderStagesImpl();
  std::uint32_t Program() const { return m_program; }
private:
  std::uint32_t m_program{0};
};
```

Read each stage's file, prepend nothing (`#version 450 core` is already in the
sources), `glCreateShader`/`glShaderSource`/`glCompileShader`, check
`GL_COMPILE_STATUS` and log the info log with the file path on failure, then
`glCreateProgram`/`glAttachShader`/`glLinkProgram` and check
`GL_LINK_STATUS`.

Deliberately **not** ported from erhe: the GLSL preamble generator, uniform
block/sampler declaration synthesis, `fragment_outputs`, and interface blocks.
catalyst's shaders declare their own `layout(binding = N)`. This is the single
largest saving in the whole plan (erhe's `shader_stages_create_info.cpp` is one
of its largest files) and it is safe precisely because there are four shaders.
Revisit only if material shader variants appear.

Also not ported: `Shader::SetMat4("uName", v)` and the uniform-location cache.
Per D3, uniforms are UBO ranges; per-draw values live in the ring buffer. The
existing `Shader` class is replaced in phase 5 by `rhi::ShaderStages` +
`rhi::Pipeline`.

### 7.2 `GL_pipeline`

erhe reference: `gl/gl_render_pipeline.cpp` (state application + the per-format
variant cache), `gl/gl_binding_state.cpp`.

```cpp
class PipelineImpl final {
public:
  PipelineImpl(Device& device, const PipelineCreateInfo& createInfo);
  ~PipelineImpl();

  void Apply(CommandList& commandList) const;   // program + fixed state + VAO
  std::uint32_t Vao() const { return m_vao; }

private:
  void BuildVao(Device& device);   // lazy, on first bind
  std::uint32_t m_program{0};
  std::uint32_t m_vao{0};
  PipelineCreateInfo m_createInfo;
};
```

`BuildVao` (DSA):

```cpp
glCreateVertexArrays(1, &m_vao);
for (const VertexAttribute& a : desc.vertexInput.attributes) {
  const GLenum type = ToGLVertexType(a.format);
  const GLint  size = ToGLComponentCount(a.format);
  const bool   normalized = (a.format == VertexFormat::UByte4_Unorm);
  glEnableVertexArrayAttrib(m_vao, a.location);
  glVertexArrayAttribFormat(m_vao, a.location, size, type,
                            normalized ? GL_TRUE : GL_FALSE, a.offset);
  glVertexArrayAttribBinding(m_vao, a.location, a.bufferBinding);
  if (a.stepRate != 0) {
    glVertexArrayBindingDivisor(m_vao, a.bufferBinding, a.stepRate);
  }
}
for (std::uint32_t binding = 0; binding < desc.vertexInput.strides.size(); ++binding) {
  glVertexArrayBindingDivisor(m_vao, binding, /* kept */ ...);
  glVertexArrayVertexBuffer(m_vao, binding, /* set per draw */ 0, 0,
                            desc.vertexInput.strides[binding]);
}
```

The VAO stores the *stride* but not the buffer name: the buffer is set per draw
by `SetVertexBuffer` via `glVertexArrayVertexBuffer`, so one VAO serves the ring
buffer's rotating slices. This is the DSA equivalent of erhe's
`set_vertex_buffer(buffer, offset, index)`.

`normalized = true` for `UByte4_Unorm` is not optional - with
`GL_FALSE` a color attribute saturates to white (this exact bug was hit and
fixed in mini2d and will reproduce here if the mapping is written from memory).

### 7.3 `GL_bind_group_layout`, `GL_bind_group`

erhe reference: `gl/gl_bind_group_layout.cpp`.

```cpp
class BindGroupLayoutImpl final {
public:
  BindGroupLayoutImpl(Device& device, const BindGroupLayoutCreateInfo& createInfo);
  const BindGroupLayoutCreateInfo& Description() const { return m_createInfo; }
private:
  BindGroupLayoutCreateInfo m_createInfo;
};
```

On GL a layout is inert - it carries the binding numbers and types so the Vulkan
backend has them, and so call sites bind by number rather than by name. Do not
add GL objects to it "because there is room"; an empty impl is the correct impl.

```cpp
class BindGroupImpl final {
public:
  BindGroupImpl(Device& device, const BindGroupCreateInfo& createInfo);
  void Apply(CommandList& commandList, std::span<const std::uint32_t> dynamicOffsets) const;
  std::uint32_t UboSnapshot(std::uint32_t binding) const;  // for Vulkan-free state checks
private:
  BindGroupCreateInfo m_createInfo;
};
```

`Apply` walks entries and issues `glBindBufferRange` (with the dynamic offset)
for buffers and `glBindTextureUnit` for sampled images. Calling it once per
draw per set is acceptable: two sets, at most six entries.

Verification of phase 4: extend `--rhi-clear` to build the real sprite pipeline
(vertex-input layout matching `SpriteInstance`, alpha blending,
`TriangleList`) plus a frame UBO at set 0 and a texture at set 1. Draw three
instanced quads. Screenshot shows three textured quads in the right place with
correct colour. This is the point where attribution errors, missing divisors and
wrong blend factors all surface at once.

---

## 8. Phase 5 - port the resource layer

From here the RHI is used for real and each phase deletes the GL code it
replaces. Never leave two paths alive past the end of a phase; that is how the
stale-cache bug in `GLStateCache` happened in the first place.

### 8.1 `Texture` (`engine/src/graphics/texture/Texture.cpp`)

Current: owns a `GLuint`, `Upload()` calls `glTexImage2D`, `Bind()` calls
`glActiveTexture`/`glBindTexture`.

New: owns `std::unique_ptr<rhi::Texture>` + `rhi::Sampler`; `Upload(width,
height, ImageFormat, pixels, generateMipmaps)` maps `ImageFormat` to
`rhi::Format` and calls `rhi::Texture::SetData`. Delete `Bind()` and `Id()`
entirely - nothing outside the RHI may bind.

The existing `resources::ImageFormat` enum (`R8`, `RGB8`, `RGBA8`, `RGBA32F`)
does not map cleanly onto `rhi::Format` (`RGBA32F` is missing from the RHI enum;
`RGB8` has no reliable RHI equivalent, because Vulkan treats 24-bpp RGB formats
as second-class - frequently unsupported for optimal tiling, so a texture that
samples fine on GL can fail to upload at all). Add `RGB8_Unorm` and
`RGBA32_Float` to `rhi::Format` now rather than converting `RGB8` to `RGBA8`
silently - a silent channel-count change moves every atlas UV by 4 bytes per
pixel and produces garbled sprites with no error.

### 8.2 `RenderTarget` (`engine/src/graphics/pipeline/RenderTarget.cpp`)

Current: `glGenFramebuffers`, `glTexImage2D(GL_RGBA16F)`,
`glRenderbufferStorage(GL_DEPTH24_STENCIL8)`, `Bind()`, `BindColorTexture()`.

New:

```cpp
class RenderTarget {
public:
  void Create(int width, int height);
  void Resize(int width, int height);

  [[nodiscard]] auto Pass() const -> rhi::RenderPass&;
  [[nodiscard]] auto Color() const -> rhi::Texture*;
  [[nodiscard]] auto Depth() const -> rhi::Texture*;

  int Width() const; int Height() const;

private:
  void Rebuild();
  int m_width{0}, m_height{0};
  std::unique_ptr<rhi::Texture>     m_color;
  std::unique_ptr<rhi::Texture>     m_depth;
  std::unique_ptr<rhi::RenderPass>  m_pass;
};
```

`Bind()` disappears: callers ask for `Pass()`, and the `RenderPassDescription`
carries the load/store that used to be `glClear`. `BindColorTexture(unit)` also
disappears; the texture is bound through a `BindGroup` in the pass that reads it.

Important: keep depth as a **texture** (`D24_Unorm_S8_Uint` with
`DepthAttachment | Sampled`), not a renderbuffer. `Renderer::ExecuteLight`
and `ExecuteClearDepth` currently bind `m_sceneRT` twice, and a renderbuffer
cannot be sampled, so the light pass could never read scene depth - which is
why `ClearDepth` exists as a separate stage today. Once depth is a texture, the
`Light` node can depth-test against the real scene depth and `ClearDepth`
becomes unnecessary. Do not delete it in this phase (that is a render-graph
change), but note it.

### 8.3 `Shader` -> `ShaderStages` + `Pipeline`

Delete `graphics::Shader`. Each of the four shader asset finalizers produces
`rhi::ShaderStages` instead of a compiled program. The `ShaderAsset` wrapper
keeps its asset identity and swap-in-on-hot-reload behaviour; on reload it
creates new `ShaderStages` and new `Pipeline`s, and the renderer replaces the
pointers. Hot reload already works this way via `GetReloadGeneration()`, so this
is a mechanical change.

The three pipelines are created once per render target format set (scene RT,
light RT, backbuffer) in `Renderer::EnsureRenderTargets`, and recreated on
resize because `colorAttachmentFormats` must match (Vulkan requirement now
expressed on GL, where it is merely ignored).

---

## 9. Phase 6 - port `SpriteBatch`, `FullscreenQuad`, add the ring buffer

### 9.1 Ring buffer

Port `mini2d/src/ring_buffer.cpp` (already correct, already tested) behind the
`rhi::RingBuffer` interface from 4.12. Two behaviours matter:

- Alignment: every `Acquire` aligns to `DeviceInfo::uniformBufferAlignment`
  (256 typically). A non-aligned offset is a silent `GL_INVALID_VALUE` on
  `glBindBufferRange`, and on Vulkan a validation error.
- Reuse: one slice per frame in flight, reclaimed when the frame owning that
  slice begins (mini2d's rule, 2.1). With `framesInFlight = 2` the buffer must
  hold two worst-case frames; never wrap into live data silently - grow or fail
  loudly instead.

### 9.2 `SpriteBatch`

erhe reference: `erhe/src/hextiles/tile_renderer.cpp` for the batching shape;
`ring_buffer_client.hpp` for the per-frame slice ownership pattern.

Current: at construction creates VAO/IBO and sets `GL_BLEND` +
`glBlendFunc` once; per group, `glBufferData` the group's instances
(`SpriteBatch.cpp:115`) and rebind shader/texture/VAO.

New:

```cpp
void SpriteBatch::Begin(const glm::mat4& viewProjection) {
  m_groupOffsets.clear();
  m_instanceCount = 0;
  // one aligned range for the whole frame's instance data
  m_frameRange = m_ring.Acquire(kMaxInstances * sizeof(SpriteInstance),
                                device.Info().uniformBufferAlignment);
  m_instanceSpan = m_frameRange.Span();
}

void SpriteBatch::DrawInstances(const SpriteInstance* data, std::size_t count,
                                const Texture* texture) {
  std::memcpy(m_instanceSpan.data() + m_instanceCount * sizeof(SpriteInstance),
              data, count * sizeof(SpriteInstance));
  m_groupOffsets.push_back({m_instanceCount, static_cast<std::uint32_t>(count),
                            texture});
  m_instanceCount += count;
  ++m_drawCalls;   // one draw per group, issued in End()
}

void SpriteBatch::End(CommandList& cmd) {
  if (m_instanceCount == 0) { m_frameRange.Release(); return; }
  cmd.SetVertexBuffer(0, m_ring.GetBuffer(), m_frameRange.Offset());
  cmd.SetIndexBuffer(m_ring.GetBuffer(), IndexFormat::UInt16, m_iboOffset);

  for (const Group& g : m_groupOffsets) {
    cmd.SetBindGroup(1, *BindGroupFor(g.texture));
    cmd.DrawIndexed(6, 0, 0, g.count, g.firstInstance);
  }
}
```

Consequences: one upload for the whole draw list instead of one per group, no
per-group `glBufferData` orphaning, no VAO/shader rebind inside the loop, and
`glDrawElementsInstancedBaseInstance` removes even the base-instance arithmetic
that the current code does on the CPU. `LastDrawCalls()` stays one per group, so
the debug UI keeps meaning the same thing.

Two constraints:
- The instance buffer and the index buffer must be the same `rhi::Buffer` (one
  ring buffer holding both, static indices uploaded once at the tail), or two
  `SetVertexBuffer`/`SetIndexBuffer` calls - the interface supports the latter,
  prefer it for clarity.
- `kMaxInstances` must be sized from the actual worst case (the demo is 144
  quads/frame; size for 4096 and log once when exceeded rather than silently
  truncating).

Bind group cache: `std::unordered_map<const rhi::Texture*, std::unique_ptr<rhi::BindGroup>>`
inside `SpriteBatch`, invalidated on texture destruction (atlas reload). In
phase 6, key on the `graphics::Texture*` and never destroy textures while the
batch lives; full invalidation handling can wait for the asset-reload pass.

### 9.3 `FullscreenQuad`

Same treatment, smaller: static position buffer + static index buffer (or a
3-vertex fullscreen triangle - prefer the triangle, it needs no index buffer
and no attributes, and fullscreen passes in `Light`/`Composite` do not need
texture coordinates because they compute UVs from `gl_FragCoord` or from
`gl_VertexID`). Converting to a triangle deletes `m_ebo`, one attribute, one
bind and the `glDrawElements` call.

Verification of phase 6: cases A and C byte-comparable to the golden images, and
`DrawCalls()` unchanged.

---

## 10. Phase 7 - port `LightRenderer`

erhe reference: `erhe_graphics/bind_group_layout.hpp` (UBO/SSBO bindings),
`ring_buffer.cpp`, and `erhe::scene_renderer` for the tiled-light buffer shape.

Current: three UBOs bound with `glBindBufferBase(..., binding, ubo)` at fixed
binding points, one SSBO for tile offsets and one for tile indices, resized with
`glBufferData`.

New: these are **static bindings, not per-draw**, so they belong in a persistent
`BindGroup` rather than the ring buffer:

```cpp
m_layout = device.CreateBindGroupLayout({
  .bindings = {
    {0, BindingType::UniformBuffer, ShaderStageFlags::Fragment},
    {1, BindingType::UniformBuffer, ShaderStageFlags::Fragment},
    {2, BindingType::UniformBuffer, ShaderStageFlags::Fragment},
    {3, BindingType::StorageBuffer, ShaderStageFlags::Fragment},
    {4, BindingType::StorageBuffer, ShaderStageFlags::Fragment},
  }});
```

`Upload()` becomes `Buffer::SetData`. The SSBO resize path is the only subtlety:
on resize the buffer may need to grow. GL allows re-specifying with
`glNamedBufferData`, Vulkan does not - so the buffer must be created once at the
**maximum** tile-grid size and grown by recreating the buffer plus the bind
group. Since the tile grid is a function of framebuffer size and
`kMaxPoint`/`kMaxSpot` are fixed, compute the worst-case size at init.

That is a real behavioural difference between the backends and must be decided
here, not discovered during the Vulkan port.

Verification: case B byte-comparable, and the light pass reads scene depth from
the sampled depth texture (assert in a test that the bound texture is
`m_sceneRT.Depth()`).

---

## 11. Phase 8 - port `TextRenderer`

erhe reference: same `SpriteBatch`/`hextiles` path - text glyphs are quads with a
UV rect, and erhe has one quad path.

Current: own VAO, VBO, shader; `glBufferData` + `glDrawArrays` per string; and a
manual `glIsEnabled(GL_DEPTH_TEST)` save/restore at `TextRenderer.cpp:75,98`
that exists only because depth state has no owner.

New: `TextLayout::BuildTextBatch` already produces vertices; emit them as
`SpriteInstance` values (the struct already carries `uvRect` and colour) into the
same ring buffer range and the same pipeline, with one group per font atlas.

```cpp
void TextRenderer::Submit(CommandList& cmd) {
  for (const auto& batch : m_batches) {
    cmd.SetBindGroup(1, *BindGroupFor(batch.fontTexture));
    cmd.DrawIndexed(6, 0, 0, batch.count, batch.firstInstance);
  }
}
```

The depth save/restore disappears with the state: text is drawn in a pass whose
pipeline declares `DepthStencilState::TestDisabled()`. If text must participate
in the same pass as sprites, give it its own pipeline with the same attachment
formats - pipelines differ, passes do not.

Verification: case A with text visible, byte-comparable, and `DrawCalls()`
drops by (labels - unique fonts).

---

## 12. Phase 9 - port `Renderer` orchestration and the game loop

`Renderer::ExecuteSprite/ExecuteLight/ExecuteComposite/ExecuteBlit/
ExecuteClearDepth` currently bind FBOs and clear directly. Each becomes:

```cpp
void Renderer::ExecuteLight() {
  rhi::RenderPassDescription pass = m_lightRT.PassDescription();
  pass.colors[0].load = rhi::LoadAction::Clear;
  pass.colors[0].clearValue = {0.0, 0.0, 0.0, 1.0};
  m_commandList->BeginRenderPass(*m_lightPass);
  // ... existing body, with Shader::SetX replaced by bind groups ...
  m_commandList->EndRenderPass();
}
```

The load/store decision moves out of the body and next to the pass identity, so
`ExecuteClearDepth` collapses into "open `m_sceneRT`'s pass with
`depth.load = Clear` and close it" - it becomes a call, not a stage.

There is no `glBindFramebuffer(GL_FRAMEBUFFER, 0)` for the backbuffer: the
composite/blit pass has an attachment with `texture == nullptr`.

Game loop (`Game.cpp:289-318`):

```cpp
if (!m_device->BeginFrame()) { continue; }
// ... resize, fixed update, update, late update ...

m_renderer->BeginFrame(cam);       // clears draw list, resets command list stats
m_stateManager.Render(*this);      // Draw(...) calls; RenderSprites/RenderLights
m_renderer->EndFrame();            // records the pass chain

ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());   // stays outside, phase 10

m_device->EndFrame();              // submit + present
```

`m_window->ClearWindow()` and `m_window->SwapBuffers()` disappear from `Game`.
ImGui's GL backend still issues its own GL calls in this phase; that is the last
remaining direct GL outside `engine/src/rhi/gl/` and it is handled in phase 10
(by either porting ImGui's draw data into a `BindGroup`+`Pipeline` pair, or by
declaring the ImGui backend an explicitly allowed exception - decide then).

Verification: all four golden cases pass, `ctest` green.

---

## 13. Phase 10 - lock-in

### 13.1 Boundary check

Replace `engine/include/engine/graphics/rhi/BackendGuard.hpp` (an `#error` that
fires based on include order, not intent) with two mechanical checks:

1. `scripts/check_rhi_boundary.py` - fail if `gl[A-Z]`, `<glad/`, or
   `GLFW_` appears under `engine/src/graphics/`, `engine/src/core/`,
   `engine/src/scene/`, `game/`. Allow `engine/src/rhi/gl/` and, temporarily,
   a single documented file for ImGui.
2. A CMake target `rhi_headers_check` compiling a TU that includes every
   `engine/include/engine/rhi/*.hpp` with the GL include directory absent from
   its interface.

Delete the `rhi/` placeholder headers (`CommandBuffer.hpp`, `Device.hpp`,
`Framebuffer.hpp`, `PipelineState.hpp`, `ResourceLayout.hpp`, `SwapChain.hpp`,
`Buffer.hpp`, `Shader.hpp`, `Texture.hpp`, `UniformBuffer.hpp`,
`VertexArray.hpp`, `RenderContext.hpp`) in the phase that supersedes each. None
survives to the end: they are the Hazel pattern, not the erhe pattern, and
keeping them alongside the real RHI means two `Shader` names in one namespace.

Also delete `engine/include/platform/opengl/` - do it now, in phase 1, rather
than waiting for this phase. It is a fourth abandoned attempt at this same
layer: eight zero-byte headers (`GLDevice`, `GLTexture`, `GLPipelineState`,
`GLCommandBuffer`, `GLFramebuffer`, `GLShader`, `GLBuffer`, `GLStateCache`), an
empty `CMakeLists.txt`, nothing referencing any of it, and a doubled include
path (`engine/include/platform/opengl/include/platform/opengl/`) that is why it
never compiled. Empty headers that promise a `GLDevice` are worse than no
headers: they read as a decision already made.

### 13.2 Frame pacing

With `framesInFlight = 2`, `BeginFrame` waits on the fence of frame
`index - (N-1)`, `EndFrame` inserts a fence after present. GL: `glFenceSync` +
`glClientWaitSync`. This must exist before the Vulkan backend, because Vulkan
will not let you bind a ring-buffer slice that is still being read.

### 13.3 What is now possible without touching call sites

- A Vulkan backend: `engine/src/rhi/vulkan/*` implementing the same `*_impl`
  classes, plus `glslang` in `ShaderStages`. Interface changes should be limited
  to `DeviceInfo` and `Transition`.
- A D3D12 backend: same shape, with the descriptor-heap caveat - keep bind
  groups at two sets of a handful of bindings (D7 already does).

Verification: `ctest` green, boundary check green, and a second full run with
`framesInFlight = 3` to prove the ring buffer's reuse rule is real.

---

## 14. Pitfalls found the hard way in mini2d

Carry these forward; every one of them presents as a visual bug with no error.

1. **`UByte4_Unorm` requires `normalized = GL_TRUE`.** With `GL_FALSE` the
   attribute returns 0..255 and every colour saturates to white.
2. **A persistent-mapped buffer must not also be `GL_DYNAMIC_STORAGE_BIT`** if
   you intend to keep calling `SetData` on it, and `glMapNamedBufferRange` must
   not be passed `GL_DYNAMIC_STORAGE_BIT`. Pick one story per buffer: mapped or
   sub-data.
3. **`glClearBufferfv` indices are attachment indices**, not enum offsets; index
   `i` corresponds to `GL_COLOR_ATTACHMENT0 + i`.
4. **Never hardcode 256** for uniform-buffer alignment; query
   `GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT`. It is 64 on some drivers and 256 on
   others, and the failure is a `GL_INVALID_VALUE` on `glBindBufferRange` that
   most bindings swallow.
5. **A render target's post-build steps must run every build**, not as
   `POST_BUILD` on the executable - resource copies (`res/`) and generated
   headers (`EmbedShaders.inc`) belong in a custom target with a real
   dependency. `POST_BUILD` silently stops running when the target is up to date.
6. **`glCheckNamedFramebufferStatus` failure renders black with no GL error.**
   Always check it at construction and log the numeric status. An incomplete
   FBO is the highest-cost bug in this phase.
7. **`glMemoryBarrier(GL_TEXTURE_FETCH_BARRIER_BIT)` is not required for
   FBO -> texture sampling within one context.** GL already orders it; that is
   why the current `Composite` pass works. It becomes required with a second
   context or non-framebuffer texture writes. Do not add it "to be safe" -
   it costs a full pipeline stall and teaches the wrong model. On Vulkan the
   equivalent is an explicit barrier, which is what `Transition` is for.
8. **Sampler state on a texture object is not portable.** GL allows
   `glTextureParameteri`; Vulkan requires a separate `VkSampler`. Always create
   a `rhi::Sampler`, even for the simplest texture - the GL backend may fold it
   into the texture, but the call site must not assume that.

---

## 15. Sizing

| Phase | New LOC | Deleted LOC | Risk |
|---|---|---|---|
| 0 | ~150 | 0 | none |
| 1 | ~500 headers | 0 | low |
| 2 | ~700 | 0 | medium (FBO completeness, DSA details) |
| 3 | ~400 | 0 | medium (state application) |
| 4 | ~350 | 0 | medium (vertex input, blend) |
| 5 | ~350 | ~450 | low |
| 6 | ~450 (incl. ring buffer ~180) | ~250 | medium (ring buffer reuse) |
| 7 | ~120 | ~120 | low |
| 8 | ~150 | ~200 | low |
| 9 | ~200 | ~250 | **high - the actual cutover** |
| 10 | ~250 | ~250 (placeholders) | low |

Net: roughly +2.7k against the current graphics layer, with the direct GL call
surface reduced from ~90 call sites to zero outside `engine/src/rhi/gl/`.

Phases 2-4 are largely a port of `mini2d` (2.1) plus the pimpl split, so they
carry less design risk than the table's LOC suggests; the new design work is
concentrated in phases 1, 5 and 6.

Phases 0-8 are additive or mechanical; phase 9 is where the engine can break.
That is why phase 0 exists and why phase 5 deletes as it ports rather than
leaving a second path.

---

## 16. erhe reference index

| erhe file | Used for |
|---|---|
| `erhe_graphics/device.hpp` | `Device`, `begin_frame`/`end_frame`, `create_*`, `get_frame_index` |
| `erhe_graphics/swapchain.hpp` | `SwapChain` split between device and present |
| `erhe_graphics/gl/gl_swapchain.hpp` | `wait_frame`/`begin_frame`/`end_frame`/`present`, capture protocol |
| `erhe_graphics/texture.hpp` | `Texture_create_info`, pimpl pattern |
| `erhe_graphics/buffer.hpp` | `Buffer_create_info`, mapping/flush API |
| `erhe_graphics/sampler.hpp` | `Sampler_create_info` |
| `erhe_graphics/shader_stages.hpp` | `Shader_stages_create_info`, stage list |
| `erhe_graphics/state/*.hpp` | pipeline state structs and presets |
| `erhe_graphics/render_pipeline.hpp` | `Render_pipeline_create_info` layout + format compatibility |
| `erhe_graphics/render_pass.hpp` | attachment descriptors, load/store |
| `erhe_graphics/render_command_encoder.hpp` | command recording API |
| `erhe_graphics/bind_group_layout.hpp` | binding types and stage flags |
| `erhe_graphics/ring_buffer.hpp` + `ring_buffer_range.hpp` | per-frame arena |
| `erhe_graphics/gl/*` | GL backend implementation of every item above |
| `erhe/src/hextiles/tile_renderer.cpp` | 2D batched quad path |
| `erhe/src/erhe/rendergraph/*` | next document (render graph), not this one |

Deliberately not taken from erhe: `erhe::Item` inheritance and the property
system, the GLSL preamble/declaration generator, `Base_render_pipeline`'s lazy
format variants, the texture heap and bindless path, thread-safe ring buffers
with CPU readback shadows, and every surface/XR/thermal/quaternion-of-adapter
concern in `device.hpp`. Each of those exists for the editor's needs; catalyst
does not have them yet, and an abstraction for a need you do not have is a
liability you carry until you do.
