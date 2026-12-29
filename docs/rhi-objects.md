# RHI objects: who is responsible for what

Reference document for the types in `engine/include/engine/rhi/`. For each type:
what it is responsible for, what it is *not*, who creates and owns it, how the
OpenGL backend will implement it, and the mistakes that type exists to prevent.

Companion docs:

- [rhi-overview.md](./rhi-overview.md) - why the RHI exists, how a frame flows
- [rhi-implementation.md](./rhi-implementation.md) - the build plan and decisions

---

## 0. The map

```text
                          +----------------+
                          |     Device     |  GPU + factory + frame clock
                          +--------+-------+
                                   | owns
              +--------------------+---------------------+
              |                    |                     |
        +-----v------+      +------v------+       +------v------+
        |  SwapChain |      | CommandList |       |  resources  |
        +------------+      +------+------+       +-------------+
                                   | uses
              +--------------------+---------------------+
              |                    |                     |
        +-----v------+      +------v------+       +------v------+
        | RenderPass |      |  Pipeline   |       |  BindGroup  |
        +------------+      +------+------+       +------+------+
                                   | owns                | owns
                          +--------v-------+      +-------v------+
                          |  ShaderStages  |      | Buffer /     |
                          |  state structs |      | Texture +    |
                          |  vertex layout |      | Sampler      |
                          +----------------+      +--------------+
```

Three rules that explain every "why is this separate":

1. **Something that exists once per process is not something that exists once per
   render target.** `Device` is per process; `RenderPass` is per target.
2. **Description ≠ object.** `PipelineCreateInfo` describes, `Pipeline` is
   compiled; `BindGroupLayout` describes, `BindGroup` binds; `RenderPassDescription`
   describes, `RenderPass` is the FBO.
3. **Data ≠ program ≠ placement ≠ recording.** `Buffer/Texture` = data,
   `ShaderStages/Pipeline/BindGroup` = program and its inputs, `RenderPass` =
   where pixels go, `CommandList` = the ordered recording.

---

## 1. `Device` - the GPU connection

Header: `engine/include/engine/rhi/Device.hpp`
Info: `engine/include/engine/rhi/DeviceInfo.hpp`

### Responsible for

- **Being the factory.** Every GPU object is created through it:
  `CreateTexture`, `CreateSampler`, `CreateBuffer`, `CreateShaderStages`,
  `CreateBindGroupLayout`, `CreateBindGroup`, `CreatePipeline`,
  `CreateRenderPass`, `CreateSwapChain`.
- **Being the frame clock.** `BeginFrame()` acquires the next image and waits
  until the frame slot being reused is no longer in use; `EndFrame()` submits
  and presents; `FrameIndex()` / `FramesInFlight()` describe where in that
  cycle you are.
- **Owning the global services.** The swapchain, the per-frame `CommandList`,
  the fences, and the `DeviceInfo` capability report.
- **Being the backend boundary.** `Device::Create` is the only place that
  names `GLDevice` / `VulkanDevice`.

### Not responsible for

- Creating the OS window or the GL context. `Window` does that (phase 2 choice
  (a)); `GLDevice` verifies a context is current and queries limits. The
  `nativeWindow` field exists for Vulkan's surface, not for GL.
- Drawing. There is no `Device::Draw`. Drawing lives on `CommandList`.
- Asset lifetime. `Device` does not own textures created through it - they are
  `unique_ptr`s owned by whoever asked for them.
- Knowing about `Renderer`, `SpriteBatch`, `RenderTarget`, or the ECS.

### Shape

```cpp
auto device = Device::Create({.nativeWindow = window.GlfwWindow(),
                              .framesInFlight = 2,
                              .vsync = true});

const DeviceInfo& info = device->Info();     // backendName, alignments, limits
if (!device->BeginFrame()) { continue; }     // may be false: minimised / no image
CommandList& cmd = device->Cmd();
// ... record ...
device->EndFrame();                          // submit + present + fence
```

`Device` is the **only** class where virtual dispatch is used for creation, and
the only one that is not pimpl. Both choices come from "there is exactly one of
these per process, and creating things is not a hot path".

### `DeviceInfo`

```cpp
std::string_view backendName;               // "OpenGL 4.5"
std::uint32_t uniformBufferAlignment;       // GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT
std::uint32_t maxColorAttachments;          // GL_MAX_COLOR_ATTACHMENTS
std::uint32_t uniformBufferBindingAlignment;
bool supportsBaseInstance;
bool supportsDynamicRendering;              // Vulkan
```

`uniformBufferAlignment` is what `RingBuffer::Acquire(size, alignment)` uses.
Never hardcode 256: it is 64 on some drivers and 256 on others, and the failure
is a swallowed `GL_INVALID_VALUE` (plan pitfall 4).

### OpenGL implementation (`GLDevice`)

```text
BeginFrame   -> wait on the fence of frame (index - framesInFlight + 1), acquire
EndFrame     -> SwapChain::Present, glFenceSync, frameIndex++
WaitIdle     -> glFinish                        (tests, screenshots, teardown)
Cmd          -> the one GLCommandList
Create*      -> return std::make_unique<Buffer>(*this, ci) etc.
Info         -> glGetIntegerv at construction, logged once
```

### Mistakes this prevents

- "Which backend am I on?" answered once, at compile time, not at every call site.
- Fence and present logic duplicated in the game loop.
- Resources created by ad-hoc `glGen*` calls scattered through `engine/graphics`.

---

## 2. `SwapChain` - the window's pixels

Header: `engine/include/engine/rhi/SwapChain.hpp`

### Responsible for

- The presentable images: `CurrentTexture()`, `Width()`, `Height()`,
  `ColorFormat()`.
- `Present()`: hand the finished image to the display.
- `Resize(width, height)`: rebuild the backbuffer after a window resize.
- Screenshots: `RequestCapture()` before the frame, `ReadBackCapture(...)` after
  present.

### Not responsible for

- Acquiring the image. `Device::BeginFrame` does that; `CurrentTexture()` is only
  valid between `BeginFrame` and `EndFrame`.
- Owning render targets, depth buffers, or passes. Those belong to whatever
  render target the game/renderer owns.
- Deciding when to present. `Device::EndFrame` calls `Present`.
- Creating itself: `Device::CreateSwapChain`.

### The `nullptr` contract

`CurrentTexture()` returns `Texture*`. On GL there is no texture object for the
default framebuffer, so it returns `nullptr`, which means **"the swapchain
image"**. This is documented in the header because it is the one place the GL
backend is not a real texture, and a Vulkan backend returning a real pointer
would change behaviour if call sites tested for `nullptr`.

`ColorAttachment{ .texture = nullptr }` is the same encoding.

### Capture protocol

```cpp
device->GetSwapChain().RequestCapture();
device->BeginFrame();
// record and present the frame
device->EndFrame();
std::uint32_t w = 0, h = 0;
std::vector<std::byte> rgba;
if (device->GetSwapChain().ReadBackCapture(w, h, rgba)) { write_ppm(...); }
```

Why arm-then-collect rather than `glReadPixels` at an arbitrary point: on GL the
draw already happened at record time, but on Vulkan nothing has executed until
submit. "blit to a readback image -> submit -> wait -> read" is the only form
that survives both (plan D6).

---

## 3. `Texture` - one GPU image

Header: `engine/include/engine/rhi/Texture.hpp`

### Responsible for

- One image with a format, dimensions, mip count and sample count.
- Uploading pixels: `SetData(data, size, level)`.
- Generating mipmaps: `GenerateMipmaps()`.

### Not responsible for

- How it is sampled (that is `Sampler`).
- Being an attachment or not. That is expressed by `TextureUsage` at creation
  and by `RenderPass` at draw time.
- Size policy, atlas packing, or asset identity. The atlas asset owns its
  `Texture`.
- Binding itself. Textures are bound through a `BindGroup`; there is no
  `Texture::Bind(unit)` in the RHI. That API is deleted when the port reaches
  `graphics::Texture` (phase 5).

### `TextureCreateInfo`

```cpp
Format        format    {Format::RGBA8_Unorm};
std::uint32_t width     {1};
std::uint32_t height    {1};
TextureUsage  usage     {TextureUsage::Sampled};
bool          mipmaps   {false};
std::uint32_t sampleCount{1};
const char*   debugName {nullptr};
```

`TextureUsage` bits:

| bit | meaning |
|---|---|
| `Sampled` | can be read by a shader |
| `ColorAttachment` | can be a color target |
| `DepthAttachment` | can be a depth target (also allows sampling if `Sampled`) |
| `CopySource` | can be blitted/read back from |
| `CopyDestination` | can be a blit/copy destination |

A depth texture used for lighting is `DepthAttachment | Sampled`. A scene color
texture is `ColorAttachment | Sampled`. A readback target is `CopyDestination |
CopySource`.

### `Format`

`R8_Unorm`, `RGB8_Unorm`, `RGBA8_Unorm`, `RGBA8_Srgb`, `RGBA16_Float`,
`R32_Float`, `RGBA32_Float`, `D24_Unorm_S8_Uint`, `Undefined`.

`RGB8_Unorm` exists because Vulkan treats 24-bpp RGB as second-class; silently
converting `RGB8` atlases to `RGBA8` would shift every atlas UV by one byte per
pixel and garble the sprites with no error (plan §8.1).

### OpenGL implementation

DSA throughout: `glCreateTextures`, `glTextureStorage2D`,
`glTextureSubImage2D`, `glTextureParameteri`, `glGenerateTextureMipmap`. Mip
level count must be decided at `glTextureStorage2D` time
(`1 + floor(log2(max(w, h)))`), because storage-allocated textures cannot be
respecified with `glTexImage2D`.

---

## 4. `Sampler` - how a texture is read

Header: `engine/include/engine/rhi/Sampler.hpp`

### Responsible for

```cpp
Filter      minFilter, magFilter, mipmapMode;
AddressMode wrapU, wrapV;
float       maxAnisotropy;
```

Nothing else. A sampler is immutable after creation.

### Not responsible for

- The image (that is `Texture`).
- Which unit it goes to (that is `BindGroup` / `BindGroupEntry`).

### Why it is a separate object

GL lets you put sampler state on the texture
(`glTextureParameteri`). Vulkan does not: `VkSampler` is a separate object, and
`VkDescriptorImageInfo` pairs a sampler with a view. Always create a
`rhi::Sampler`, even for the simplest texture (plan pitfall 8). On GL the backend
may conceptually fold it into the texture; the call site must not assume that.

---

## 5. `Buffer` - one block of GPU memory

Header: `engine/include/engine/rhi/Buffer.hpp`
Implementation: `engine/src/rhi/Buffer.cpp`, `engine/src/rhi/gl/gl_buffer.{hpp,cpp}`

### Responsible for

- Allocating `capacity` bytes of storage with a set of usage flags.
- Writing into it: `SetData(offset, size, data)`.
- Persistent mapping for buffers that are rewritten every frame:
  `Map()` -> `std::span<std::byte>`, `Flush(offset, size)`.
- Reporting `Capacity()`.

### Not responsible for

- Where the data is used. That is the `BindGroup` (binding + offset + size) and
  the vertex-input layout (stride + attribute offsets).
- Reclaiming slices for frames in flight. That is `RingBuffer`.
- Being a vertex/index buffer or a uniform buffer at the API level: that is
  `BufferUsage`, and it selects the GL storage/draw hint, but there is only one
  `Buffer` type.

### `BufferCreateInfo`

```cpp
std::size_t capacity{0};
BufferUsage usage{BufferUsage::None};
const void* initData{nullptr};
const char* debugName{nullptr};
```

`BufferUsage` bits:

| bit | meaning |
|---|---|
| `Vertex` / `Index` | consumed by `SetVertexBuffer` / `SetIndexBuffer` |
| `Uniform` | bound as a uniform buffer / UBO range |
| `Storage` | bound as a shader storage buffer (light lists) |
| `CpuWritable` | permanently mapped, written through `Map()` |
| `GpuReadable` | copy destination / readback |

### The two storage stories

The implementation picks one from the usage flags, and the choice is visible in
behaviour:

| | `CpuWritable` | otherwise |
|---|---|---|
| GL creation | `glNamedBufferStorage(MAP_WRITE｜PERSISTENT｜COHERENT)` | `glNamedBufferData(STATIC/DYNAMIC_DRAW)` |
| `SetData` | writes through the map (`memcpy`) | `glNamedBufferSubData` |
| `Map` | already mapped for the buffer's lifetime | maps on demand |
| `Flush` | no-op (coherent) | `glFlushMappedNamedBufferRange` if mapped |
| `Unmap` | no-op (buffer owns the map) | releases the map |

`GL_DYNAMIC_STORAGE_BIT` is deliberately **not** set for the persistent path:
sub-data on such a buffer is `GL_INVALID_OPERATION`, and mixing the two stories
is plan pitfall 2. Pick one per buffer.

### Mistakes this prevents

- "Created but never allocated": construction either allocates or throws/logs.
- Orphaning every frame with `glBufferData(nullptr, ...)`.
- Forgetting `GL_MAP_COHERENT_BIT` and then flushing at the wrong time.

---

## 6. `RingBuffer` - the per-frame arena

Header: `engine/include/engine/rhi/RingBuffer.hpp`

### Responsible for

- Slicing **one** `Buffer` (created with `CpuWritable`) into aligned, per-frame
  ranges: `Acquire(size, alignment)` -> `RingBufferRange`.
- Aligning each range to `DeviceInfo::uniformBufferAlignment`, so the offset is
  legal for `glBindBufferRange` / `vkCmdBindDescriptorSets` dynamic offsets.
- Recycling: `OnFrameCompleted(frameIndex)` releases the slice owned by that
  frame.

### Not responsible for

- The data layout inside a range. Callers `memcpy` into `Range.Span()`.
- Binding. Callers pass `Range.Offset()` to `SetBindGroup` as a dynamic offset.
- Thread safety. catalyst is single-threaded: erhe's mutexes, CPU shadows and
  worker publication lists are deliberately not ported (§16 of the plan).

### The rule

> A slice is reclaimed when the next frame that owns it begins.

With `framesInFlight = 2`, the buffer must hold two worst-case frames:

```text
+----------------+----------------+----------------+----------------+
| frame N-1 data | frame N data   | free           | ...            |
+----------------+----------------+----------------+----------------+
```

`RingBufferRange` is a move-only handle. Its destructor releases the
reservation, not the memory; the memory belongs to the `Buffer`.

### Mistakes this prevents

- Per-group `glBufferData` reallocations inside a draw loop.
- Reusing bytes the GPU is still reading (which only manifests on Vulkan, or on
  GL with a fence bug).
- Misaligned UBO offsets, which GL silently rejects.

---

## 7. `ShaderStages` - the compiled program

Header: `engine/include/engine/rhi/ShaderStages.hpp`

### Responsible for

- Reading the stage sources, compiling them, and linking one program.
- Reporting `Name()` (the asset/debug name).

### Not responsible for

- Uniform values. There is no `SetMat4`, no uniform-location cache: per D3,
  uniforms live in UBO ranges and are bound through `BindGroup`.
- Fixed-function state. That is `Pipeline`.
- Binding numbers. Shaders declare their own `layout(binding = N)`; there is no
  GLSL preamble generator or reflection-driven declaration synthesis.
- Hot reload policy. The asset layer creates new `ShaderStages` and new
  `Pipeline`s and swaps the pointers.

### Shape

```cpp
ShaderStagesCreateInfo ci;
ci.name = "sprite";
ci.stages.push_back({.stage = ShaderStage::Vertex,   .path = "res/shaders/sprite.vert"});
ci.stages.push_back({.stage = ShaderStage::Fragment, .path = "res/shaders/sprite.frag"});
auto stages = device->CreateShaderStages(ci);
```

`defines` is empty today. It exists because a Vulkan backend may need to inject
`#version`-adjacent switches for SPIR-V compilation.

---

## 8. Pipeline state structs - the immutable description of fixed-function state

Header: `engine/include/engine/rhi/PipelineState.hpp`

These are plain values. Nothing here has a backend handle, a GLenum, or a
reference to a device.

| Struct | Fields | GL mapping |
|---|---|---|
| `ColorBlendState` | `enabled`, `rgb{equation, source, destination}`, `alpha{...}`, `writeR/G/B/A` | `glEnable(GL_BLEND)`, `glBlendEquationSeparate`, `glBlendFuncSeparate`, `glColorMask` |
| `DepthStencilState` | `depthTest`, `depthWrite`, `depthCompare`, `stencilTest` | `glEnable(GL_DEPTH_TEST)`, `glDepthMask`, `glDepthFunc`, stencil enable |
| `RasterizationState` | `cullMode`, `frontFace`, `scissorTest` | `glEnable(GL_CULL_FACE)`, `glCullFace`, `glFrontFace`, `glEnable(GL_SCISSOR_TEST)` |
| `InputAssemblyState` | `topology` | `glDrawArrays`/`glDrawElements` mode |
| `MultisampleState` | `sampleCount` | implied by the target's sample count; Vulkan needs it explicitly |
| `VertexInputLayout` | `attributes`, `strides` | VAO setup |

Presets exist because they encode the only combinations the engine uses:

```cpp
ColorBlendState::AlphaBlend();    // SRC_ALPHA / ONE_MINUS_SRC_ALPHA
ColorBlendState::Disabled();
DepthStencilState::TestDisabled();
DepthStencilState::TestEnabled(); // test + write, Less
```

### `VertexInputLayout`

```cpp
class VertexAttribute {
  std::uint32_t location;       // shader attribute location
  std::uint32_t bufferBinding;  // which vertex buffer
  VertexFormat  format;         // Float, Float2..4, UByte4_Unorm, UShort2/4
  std::uint32_t offset;         // byte offset inside the vertex
  std::uint32_t stepRate;       // 0 per vertex, 1 per instance
};
std::vector<VertexAttribute> attributes;
std::vector<std::uint32_t>   strides;   // indexed by bufferBinding
```

This is `VkVertexInputAttributeDescription` + `VkVertexInputBindingDescription`
field for field, and `D3D12_INPUT_ELEMENT_DESC` field for field. On GL it builds
a VAO; the VAO never appears in the interface.

Two traps encoded here:

- `UByte4_Unorm` **must** map to `normalized = GL_TRUE`; with `GL_FALSE` colors
  saturate to white (plan pitfall 1).
- The VAO stores the stride but not the buffer name. The buffer is bound per draw
  with `SetVertexBuffer`, which is what lets one VAO serve the ring buffer's
  rotating slices.

---

## 9. `Pipeline` - program + state + vertex input

Header: `engine/include/engine/rhi/Pipeline.hpp`

### Responsible for

- Being the complete, immutable answer to "how is the hardware configured for
  this draw". It aggregates:
  - `shaderStages`
  - `vertexInput`
  - `bindGroupLayouts` (index = set number)
  - `colorBlend`, `depthStencil`, `rasterization`, `inputAssembly`, `multisample`
  - `colorAttachmentFormats`, `depthAttachmentFormat`, `sampleCount`
- On GL: applying that state at bind time and owning the lazily built VAO (kept
  inside `PipelineImpl`).

### Not responsible for

- Uniform or texture values (that is `BindGroup`).
- Which pass it is used in. It only has to be *compatible* with the pass's
  attachment formats.
- Being edited. There is no `Pipeline::SetDepthTest`. A different state is a
  different pipeline.

### Why formats are part of it

Vulkan requires a pipeline to be created for an exact render-pass format
combination. Baking formats into the description now means pipelines are already
created per render-target format set, and resizing a target recreates them -
which is a no-op requirement on GL and a hard requirement on Vulkan. Being
created eagerly per target (three of them) is simpler than erhe's lazy
per-format variant cache.

### Example

```cpp
PipelineCreateInfo info;
info.name = "sprite";
info.shaderStages = spriteStages.get();
info.vertexInput = spriteVertexLayout();
info.bindGroupLayouts = {frameLayout.get(), textureLayout.get()}; // set 0, set 1
info.colorBlend = ColorBlendState::AlphaBlend();
info.depthStencil = DepthStencilState::TestDisabled();
info.colorAttachmentFormats = {Format::RGBA16_Float};
auto spritePipeline = device->CreatePipeline(info);
```

---

## 10. `BindGroupLayout` and `BindGroup` - wiring data to the program

Headers: `engine/include/engine/rhi/BindGroupLayout.hpp`, `BindGroup.hpp`

### `BindGroupLayout` - the form

```cpp
BindGroupLayoutBinding{ .binding = 0, .type = BindingType::UniformBuffer,
                        .stages = ShaderStageFlags::Vertex, .dynamicOffset = true };
```

- Responsible for: binding numbers, binding types, which shader stages see them,
  and whether an entry takes a dynamic offset.
- Not responsible for: any actual buffer or texture. On GL the impl is inert; it
  exists so the Vulkan backend can create `VkDescriptorSetLayout` and so call
  sites bind by number, not by name.

`BindingType` is `UniformBuffer`, `StorageBuffer`, `SampledImage`.
`dynamicOffset = true` is what lets `SetBindGroup(0, group, {ringOffset})` select
a different UBO range per draw without recreating the group.

### `BindGroup` - the filled-in form

```cpp
BindGroupEntry{ .binding = 0, .buffer = ring.GetBuffer(),
                .offset = 0, .size = frameBytes };
BindGroupEntry{ .binding = 1, .texture = atlasTexture, .sampler = linearSampler };
```

- Responsible for: mapping binding numbers to concrete resources, and applying
  them (`glBindBufferRange`, `glBindTextureUnit`).
- Not responsible for: owning the resources. Entries are non-owning pointers; the
  `Texture`/`Buffer` must outlive the group.

### Why groups are objects created up front

erhe writes descriptors during command recording against per-frame pools. That
requires pool management and a per-frame ring of descriptor sets. catalyst has at
most two sets per pipeline (set 0 = frame uniforms, set 1 = one texture +
sampler), so groups can be created once and cached (`atlas -> BindGroup`). No
descriptor writes happen mid-recording, which is also the Vulkan-correct shape.

---

## 11. `RenderPass` - where the pixels go

Header: `engine/include/engine/rhi/RenderPass.hpp`

### Responsible for

- The attachment list and viewport for a group of draws:
  `RenderPassDescription{ colors, depth, x, y, width, height }`.
- Load/store policy per attachment:
  - `LoadAction::Clear` -> clear to `clearValue` / `clearDepth` + `clearStencil`
  - `LoadAction::Load` -> preserve previous contents
  - `LoadAction::DontCare` -> contents are undefined (cheapest)
  - `StoreAction::DontCare` -> discard after the pass (`glInvalidateFramebuffer`)
- On GL: owning the FBO and the renderbuffers needed for a depth-only pass.

### Not responsible for

- Containing draws. It is opened and closed around them.
- Choosing a pipeline. Any number of compatible pipelines can be used inside it.
- Clearing via a separate API. `glClearColor` + `glClear` disappear: the clear is
  a property of the attachment (`load` + `clearValue`), executed by
  `BeginRenderPass` with `glClearBufferfv`/`glClearBufferfi`.
- Image layout tracking. `ResourceState`/`Transition` are deferred to the render
  graph.

### `ColorAttachment` / `DepthAttachment`

```cpp
struct ColorAttachment {
  const Texture* texture;          // nullptr = the swapchain image
  LoadAction     load;
  StoreAction    store;
  std::array<double, 4> clearValue;
};
struct DepthAttachment {
  const Texture* texture;
  LoadAction     load;
  StoreAction    store;
  double         clearDepth;
  std::uint8_t   clearStencil;
};
```

### Construction rules (GL backend)

1. `glCreateFramebuffers`.
2. Attach each non-null color texture with `glNamedFramebufferTexture`.
3. Depth: attach the texture if it has `DepthAttachment` usage. A depth-only pass
   over the scene target must attach the *same* depth texture, not a fresh one,
   or the light pass reads stale depth.
4. `glCheckNamedFramebufferStatus` - fail loudly. An incomplete FBO renders black
   with no GL error; this is the most expensive bug in the phase (pitfall 6).

### Mistakes this prevents

- FBO binding and clearing scattered through `Renderer::Execute*`.
- A pass whose attachment formats do not match the pipeline (Vulkan error, GL
  silent misbehaviour).
- Reading a renderbuffer where a sampleable depth texture is required.

---

## 12. `CommandList` - the recording

Header: `engine/include/engine/rhi/CommandList.hpp`

### Responsible for

Recording, in order:

| Method | Effect |
|---|---|
| `BeginRenderPass(pass)` | bind attachments, viewport, perform clears |
| `EndRenderPass()` | discard `DontCare` attachments |
| `SetPipeline(pipeline)` | apply the full pipeline state (GL) / bind it (Vulkan) |
| `SetBindGroup(set, group, offsets)` | bind descriptor set, apply dynamic offsets |
| `SetVertexBuffer(binding, buffer, offset)` | bind a vertex buffer at byte offset |
| `SetIndexBuffer(buffer, format, offset)` | bind the index buffer |
| `SetViewport(x, y, w, h)` / `SetScissor(...)` | dynamic viewport / scissor |
| `Draw(vertexCount, firstVertex)` | non-indexed draw |
| `DrawIndexed(indexCount, firstIndex, vertexOffset, instanceCount, firstInstance)` | indexed (instanced) draw |
| `Transition(texture, before, after)` | declared image state change |

### Not responsible for

- Executing. On GL most calls execute immediately; on Vulkan they are recorded
  until submit. Call sites must be written for the Vulkan semantics (D6).
- Owning resources. Every pointer passed in must outlive submission.
- Creating pipelines or bind groups.
- Submitting or presenting (that is `Device::EndFrame`).

### The two semantics, side by side

```text
GL:      BeginFrame | record==execute | EndFrame: present
Vulkan:  BeginFrame | record           | EndFrame: submit, present, fence
```

Consequences:

- `Transition` is a documented no-op on GL; GL already orders framebuffer writes
  and texture reads within one context, and adding a barrier "to be safe" costs
  a pipeline stall and teaches the wrong model (pitfall 7).
- Pixel readback cannot happen mid-recording. Screenshots are
  `blit -> submit -> wait -> read` (section 2).
- State diffing in `SetPipeline` is an optimization, never a correctness
  requirement.

---

## 13. Ownership and lifetime rules

| Type | Created by | Owned by | Freed by |
|---|---|---|---|
| `Device` | `Device::Create` | game | `unique_ptr` |
| `SwapChain` | `Device::CreateSwapChain` | `Device` | `Device` |
| `CommandList` | `Device::Cmd` | `Device` | `Device` |
| `Texture` | `Device::CreateTexture` | caller (`RenderTarget`, atlas, ...) | `unique_ptr` |
| `Sampler` | `Device::CreateSampler` | caller | `unique_ptr` |
| `Buffer` | `Device::CreateBuffer` | caller (`RingBuffer`) | `unique_ptr` |
| `RingBuffer` | constructor | caller (`SpriteBatch`) | destructor |
| `ShaderStages` | `Device::CreateShaderStages` | asset / renderer | `unique_ptr` on reload |
| `Pipeline` | `Device::CreatePipeline` | renderer | `unique_ptr` on reload/resize |
| `BindGroupLayout` | `Device::CreateBindGroupLayout` | batch/renderer | `unique_ptr` |
| `BindGroup` | `Device::CreateBindGroup` | batch cache | `unique_ptr` |
| `RenderPass` | `Device::CreateRenderPass` | `RenderTarget` | `unique_ptr` on resize |

Rules:

1. **A resource must outlive every recorded command that references it.** This is
   trivially true on GL and false the moment Vulkan defers execution. Rebuild
   resources only while idle (resize, reload), never mid-frame.
2. **Non-owning pointers everywhere in the interface.** `BindGroupEntry`,
   `ColorAttachment`, `PipelineCreateInfo` all hold raw pointers. Ownership stays
   with the caller.
3. **`CommandList` never owns anything.** It is a recorder, not a container.

---

## 14. The resize path (all of these objects at once)

```text
Window resize event
  -> SwapChain::Resize(w, h)
  -> RenderTarget::Resize(w, h)
       -> destroy/recreate Textures (color + depth)
       -> destroy/recreate RenderPass (attachments changed)
  -> recreate Pipelines            (colorAttachmentFormats changed)
  -> recreate per-texture BindGroups if textures were recreated
  -> SpriteBatch ring buffer unchanged (size is a function of worst-case frame,
     not framebuffer size)
```

This is why `Pipeline` carries formats and why `RenderPass` is per target rather
than per frame.

---

## 15. The hot-reload path

```text
asset reload
  -> new ShaderStages from the edited source
  -> new Pipelines built from the new ShaderStages (same state, same formats)
  -> renderer swaps the unique_ptrs, old objects destroyed
```

`BindGroup`s do not change (they reference textures and buffers, not programs).
That is only true because `ShaderStages` has no uniform-location state.

---

## 16. Current implementation status

| Type | Public header | Public `.cpp` | GL header | GL `.cpp` |
|---|---|---|---|---|
| `Device` | yes | stub (0 B) | `gl_device.hpp` (no ctor / `Create*`) | missing |
| `SwapChain` | yes | stub (0 B) | `gl_swapchain.hpp` (skeleton) | missing |
| `Texture` | yes | partial | `gl_texture.hpp` | missing |
| `Sampler` | yes | stub (0 B) | empty | missing |
| `Buffer` | yes | **complete** | **complete** | **complete** |
| `ShaderStages` | yes | stub (0 B) | empty | missing |
| `Pipeline` | yes | `Pipelie.cpp` (0 B, typo) | empty | missing |
| `BindGroupLayout` | yes | stub (0 B) | empty | missing |
| `BindGroup` | yes | stub (0 B) | empty | missing |
| `RenderPass` | yes | stub (0 B) | empty | missing |
| `CommandList` | yes | stub (0 B) | empty | missing |
| `RingBuffer` | yes | stub (0 B) | n/a | n/a |

Notes on the current tree:

- Backend headers currently live in `engine/include/engine/rhi/gl/`. The plan puts
  them in `engine/src/rhi/gl/` so that `<glad/gl.h>` cannot leak into the public
  include tree; move them when the boundary check lands (phase 10).
- `GLDevice` is the concrete `Device`; `gl_objects.hpp` still mentions a
  `DeviceImpl` that does not exist. Either rename to `GLDevice` in `GLBuffer` or
  drop the back-pointer.
- `engine/CMakeLists.txt` calls `target_sources(engine ...)` before
  `add_library(engine ...)`, so the RHI sources and the `CATALYST_RHI_GL` define
  are silently dropped. Nothing in `engine/src/rhi/` is compiled yet.

---

## 17. FAQ

**Is `Device` the window?**
No. `Window` owns the OS window and the GL context. `Device` assumes the context
is current, owns frames/fences/resources, and only takes `nativeWindow` for
Vulkan's surface.

**Why does `Device` return a `CommandList` instead of having draw methods?**
So that "record now, execute at submit" is expressible. On Vulkan the commands
must be recorded into a buffer; putting `Draw` on `Device` would hide that.

**Do I need a `RenderPass` per frame?**
No. One per render target, created/rebuilt on resize. A frame *opens* passes; it
does not create them.

**Can two pipelines use the same `RenderPass`?**
Yes, as long as their `colorAttachmentFormats` / `depthAttachmentFormat` /
`sampleCount` are compatible.

**Why is `RenderPass` not called `Framebuffer`?**
Because it also carries the load/store policy and the viewport. Vulkan has a
separate `VkRenderPass` and `VkFramebuffer`; the RHI folds both into the
description plus the backend object.

**Why does `Pipeline` need the vertex layout if the VAO holds it?**
Because Vulkan and D3D12 compile the layout into the pipeline/PSO. The VAO is a
GL implementation detail (`PipelineImpl` owns it).

**Where do `SetMat4`-style uniforms go?**
Nowhere. Per-draw data is a 256-byte-aligned range of a `RingBuffer`, bound with
`SetBindGroup(set, group, {offset})`. Per-frame data is a persistent
`BindGroup`. There is no uniform-by-name API.

**What if I only have one texture and no uniforms?**
You still create a `BindGroupLayout` with one `SampledImage` binding and one
`BindGroup`. The layout is inert on GL but is the thing the Vulkan backend needs.
