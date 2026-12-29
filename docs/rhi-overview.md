# The RHI: what it is and how it works

This document explains the *concept* behind `engine/rhi` - what an RHI is, why
catalyst has one, and how a frame flows through it. It is the companion to
[rhi-implementation.md](./rhi-implementation.md), which is the build plan
(phases, files, erhe references). Read this one to understand the machine; read
that one to build it.

At the time of writing, only the interface exists (`engine/include/engine/rhi/`,
phase 1). No implementation is compiled yet. Everything below describes the
contract those headers define; the OpenGL backend that satisfies it arrives in
phases 2-4.

For the asset-side pipeline that feeds this RHI today, see
[assets-resources-graphics-pipeline.md](./assets-resources-graphics-pipeline.md):
how CPU assets and resources stay graphics-free and how the render layer owns
GPU resource caches.

---

## 1. The problem

Before the RHI, every renderer touched OpenGL directly:

```cpp
glBindFramebuffer(GL_FRAMEBUFFER, m_sceneRT.Fbo());
glViewport(0, 0, width, height);
glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
m_shader->Bind();
m_shader->SetMat4("uProjection", projection);
m_atlas->Bind(0);
glDrawElementsInstanced(...);
```

Three costs come with that:

1. **Lock-in.** Adding Vulkan or D3D12 means editing every one of those call
   sites, not adding a backend.
2. **Hidden state.** `glEnable(GL_BLEND)` here, `glDisable(GL_DEPTH_TEST)` there,
   and a save/restore around a text renderer because nothing owns depth state.
   The bug is never in the line that reads wrong.
3. **Unverifiable boundaries.** Nothing stops a new file from including
   `<glad/gl.h>` and reaching around the abstraction.

## 2. What an RHI is

An RHI (Render Hardware Interface) is **the smallest API surface a renderer
needs from a graphics API, expressed in terms that are not any one API**.

Concretely, for catalyst:

- It is a set of types: `Device`, `Texture`, `Buffer`, `Sampler`,
  `ShaderStages`, `Pipeline`, `BindGroup`, `RenderPass`, `CommandList`,
  `SwapChain`, `RingBuffer`.
- It is **not** a render graph, a material system, a shader language, an
  allocator, or a scene abstraction. Those live above it (or do not exist yet).
- It is **not** allowed to leak a backend type. `engine/include/engine/rhi/*.hpp`
  includes no GL, Vulkan, D3D, GLFW or glad header. That is a hard rule, and
  phase 10 turns it into a CI check.
- It is **not** a wrapper that makes GL look like Vulkan with virtual calls
  everywhere. It is a description of the work, which each backend translates.

The measure of success: porting a renderer to the RHI should be a mechanical
edit, and adding a Vulkan backend should touch `engine/src/rhi/vulkan/` plus
`DeviceInfo` - not `SpriteBatch`, not `Renderer`, not the game loop.

## 3. Where it sits

```text
+-------------------------------------------------------------+
| game / scene / ECS                                          |
+-------------------------------------------------------------+
| engine/src/graphics   Renderer, SpriteBatch, TextRenderer,  |
|                       LightRenderer, RenderTarget           |
+-------------------------------------------------------------+
| engine/include/engine/rhi   <-- the contract (this doc)     |
+-------------------------------------------------------------+
| engine/src/rhi/**/*.cpp     <-- dispatch: picks one backend |
| engine/src/rhi/gl/          <-- OpenGL 4.5 implementation   |
| engine/src/rhi/vulkan/      <-- later                       |
+-------------------------------------------------------------+
| glad / GLFW / Vulkan loader -> driver                       |
+-------------------------------------------------------------+
```

Two rules keep the picture honest:

- **Downward only.** Anything may call into the RHI. The RHI calls down into a
  backend. The backend never knows about `SpriteBatch` or the ECS.
- **One backend per binary.** `CATALYST_RHI_GL` or `CATALYST_RHI_VULKAN` is a
  compile definition. There is no runtime factory, no `switch (backend)`.

## 4. Two mechanisms that make it backend-neutral

### 4.1 Compile-time backend selection

Every public entry point is a thin `.cpp` that includes exactly one backend
header:

```cpp
// engine/src/rhi/Texture.cpp
#include "engine/rhi/Texture.hpp"

#if defined(CATALYST_RHI_GL)
#  include "engine/rhi/gl/gl_texture.hpp"     // defines class TextureImpl final
#elif defined(CATALYST_RHI_VULKAN)
#  include "engine/rhi/vulkan/vulkan_texture.hpp"
#else
#  error "No RHI backend selected"
#endif

namespace engine::rhi {

Texture::Texture(Device& device, const TextureCreateInfo& createInfo)
    : m_impl{std::make_unique<TextureImpl>(device, createInfo)} {}

Texture::~Texture() = default;

void Texture::SetData(const void* data, std::uint32_t size, std::uint32_t level) {
  m_impl->SetData(data, size, level);
}

} // namespace engine::rhi
```

The public class has a fixed shape. The backend supplies `TextureImpl`. No
virtual function is involved in `SetData`, `Map`, or `Width()` - the compiler
inlines through the pimpl - and a missing backend is a compile error, not a
runtime null check.

Only `Device` and `CommandList` are polymorphic, because there is exactly one of
each per process and per frame, so their vtable cost is irrelevant.

### 4.2 Resources are owned objects, not handles

```cpp
// Call sites look like this:
auto texture = device.CreateTexture({.format = Format::RGBA8_Srgb,
                                     .width  = 1024,
                                     .height = 1024,
                                     .usage  = TextureUsage::Sampled});
```

`std::unique_ptr<rhi::Texture>`. No `Device::Destroy`, no integer ids, no handle
tables, no "use after destroy" class of bug - the destructor releases the GPU
object. Renderers hold `rhi::Texture*` (non-owning) the same way they hold any
other borrowed pointer.

This is why there is no `ResourceManager` in the RHI. Ownership stays where it
already is: `RenderTarget` owns its color/depth textures, the atlas asset owns
its texture, `SpriteBatch` owns its ring buffer.

## 5. The object model

> Per-type responsibilities, ownership and gotchas are in
> [rhi-objects.md](./rhi-objects.md). This section is the summary.

| Type | Created by | Owns | Lifetime |
|---|---|---|---|
| `Device` | `Device::Create` | swapchain, command list, fences | process |
| `SwapChain` | `Device::CreateSwapChain` / `GetSwapChain` | backbuffer images | process / resize |
| `Texture` | `Device::CreateTexture` | GPU image | owner's choice |
| `Sampler` | `Device::CreateSampler` | filter/wrap state | usually long-lived |
| `Buffer` | `Device::CreateBuffer` | GPU memory | owner's choice |
| `ShaderStages` | `Device::CreateShaderStages` | compiled program(s) | until hot reload |
| `BindGroupLayout` | `Device::CreateBindGroupLayout` | binding numbers/types | pipeline lifetime |
| `BindGroup` | `Device::CreateBindGroup` | actual bindings | cached per texture |
| `Pipeline` | `Device::CreatePipeline` | program + fixed state + VAO (GL) | until reload/resize |
| `RenderPass` | `Device::CreateRenderPass` | attachment set (FBO on GL) | per render-target |
| `CommandList` | `Device::Cmd` | recorded commands | per frame |
| `RingBuffer` | constructor | one `Buffer` sliced per frame | long-lived |

The dependency graph is acyclic and one-directional:

```text
Device
  +-- SwapChain
  +-- CommandList ------ uses ----> RenderPass, Pipeline, BindGroup, Buffer
  +-- resources (Texture, Sampler, Buffer, ShaderStages, BindGroupLayout, Pipeline)

Pipeline  needs  ShaderStages + BindGroupLayouts + vertex layout + state + formats
BindGroup needs  BindGroupLayout + (Buffer | Texture + Sampler)
RenderPass needs Texture attachments (or nullptr = swapchain image)
```

Note the last line: a `RenderPass` is a *description of attachments*, not a
sequence of draws. Draws go into a `CommandList` between `BeginRenderPass` and
`EndRenderPass`.

## 6. Pipeline state is a value, not global state

GL's model is mutable globals: you enable blend, set the blend func, set depth
test, bind a VAO, and hope the previous draw left things in a known state.
Vulkan and D3D12 bake that same information into an immutable pipeline object
at creation time.

The RHI follows Vulkan here (which is also what GL *should* be used like):

```cpp
PipelineCreateInfo info;
info.name             = "sprite";
info.shaderStages     = spriteStages.get();
info.vertexInput      = spriteVertexLayout();     // explicit attributes, no VAO
info.bindGroupLayouts = {frameLayout.get(), textureLayout.get()};  // set 0, set 1
info.colorBlend       = ColorBlendState::AlphaBlend();
info.depthStencil     = DepthStencilState::TestDisabled();
info.inputAssembly    = {.topology = PrimitiveTopology::TriangleList};
info.colorAttachmentFormats = {Format::RGBA16_Float};
```

Consequences that matter in practice:

- **No `glEnable` outside the backend.** `GLCommandList::SetPipeline` applies the
  whole description once. On GL it is a handful of state calls; on Vulkan the
  state is already baked in and `SetPipeline` is one `vkCmdBindPipeline`.
- **State diffs are an optimization, never a correctness requirement.** Applying
  the full state every bind is always correct.
- **Vertex input is described, not stored.** `VertexAttribute{location,
  bufferBinding, format, offset, stepRate}` is field-for-field
  `VkVertexInputAttributeDescription` and `D3D12_INPUT_ELEMENT_DESC`. The GL
  backend builds a VAO from it; the VAO itself never appears in the interface.

## 7. Bindings: two descriptor sets, dynamic offsets

The old code bound uniforms by name (`shader->SetMat4("uProjection", m)`), which
requires a per-shader location cache and a `glGetUniformLocation` call, and does
not map to Vulkan at all.

The RHI uses **descriptor sets with explicit binding numbers**, written by hand
in the shader:

```glsl
// valid GLSL for GL 4.5 and Vulkan, unchanged
layout(std140, binding = 0) uniform Frame {
    mat4 uProjection;
    vec3 uAmbientColor;
};
layout(binding = 1) uniform sampler2D uTexture;
```

and in C++:

```cpp
// set 0: per-frame uniforms, one range of a ring buffer
cmd.SetBindGroup(0, *m_frameGroup, {static_cast<std::uint32_t>(m_frameRange.Offset())});

// set 1: per-texture, created once and cached (atlas -> BindGroup)
cmd.SetBindGroup(1, *BindGroupFor(atlasTexture));
cmd.DrawIndexed(6, 0, 0, instanceCount, firstInstance);
```

Why this shape:

- **Per-draw data is not a uniform update.** It is a slice of a `RingBuffer`
  bound with a byte offset (`uniformBufferAlignment`, queried per device - 64 on
  some drivers, 256 on others). That maps to `glBindBufferRange`,
  `vkCmdBindDescriptorSets` with `pDynamicOffsets`, and a D3D12 root CBV with an
  offset, without changing the call site.
- **No push constants.** Vulkan-only, capped at 128 bytes, and D3D12 does not
  have them. A ring-buffer range works everywhere.
- **Bind groups are objects, created up front.** Nothing writes descriptors in
  the middle of command recording, and there are no per-frame descriptor pools
  to manage. catalyst needs at most two sets per pipeline.
- **Set numbers are part of the contract.** `bindGroupLayouts[0]` is set 0,
  `bindGroupLayouts[1]` is set 1. Changing the order changes the shader.

## 8. Render passes: attachments and load/store

A render pass answers two questions: *where do pixels go*, and *what happens to
what was already there*.

```cpp
RenderPassDescription desc;
desc.colors.push_back({
  .texture    = m_lightRT.Color(),          // nullptr = the swapchain image
  .load       = LoadAction::Clear,
  .store      = StoreAction::Store,
  .clearValue = {0.0, 0.0, 0.0, 1.0},
});
desc.depth = {
  .texture    = m_sceneRT.Depth(),          // sampled later by the light pass
  .load       = LoadAction::Load,
  .store      = StoreAction::Store,
};
desc.width = width;
desc.height = height;
```

- `LoadAction::Clear` → `glClearBufferfv` / `loadOp = CLEAR`. `Load` → read the
  previous contents. `DontCare` → undefined contents, cheapest.
- `StoreAction::DontCare` → `glInvalidateFramebuffer` (GL) / `storeOp = DONT_CARE`
  (Vulkan). Use it for attachments nobody reads afterwards.
- `texture == nullptr` means "the swapchain image". On GL that is FBO 0; on
  Vulkan it is the acquired image. It is the only place where the two backends
  differ in *shape*, and it is documented in `SwapChain.hpp`.

The pass does not contain draws. It is opened and closed around them:

```cpp
cmd.BeginRenderPass(*pass);
cmd.SetPipeline(*pipeline);
cmd.SetBindGroup(0, *frameGroup, {offset});
// ... draws ...
cmd.EndRenderPass();
```

## 9. Recording model: write now, execute later

GL executes commands the moment you call them. Vulkan records into a command
buffer and executes at `vkQueueSubmit`. If call sites are written against GL's
model, moving to Vulkan means rewriting them.

The RHI therefore has **record-then-submit semantics**, even on GL:

```text
record:  BeginFrame -> [BeginRenderPass ... Draw ... EndRenderPass]* -> EndFrame
GL:      most commands execute immediately; EndFrame presents
Vulkan:  commands are recorded; EndFrame submits and presents
```

What this buys and costs:

- **Frame code is backend-agnostic.** The same `Renderer::EndFrame` works on
  both, because it never assumes a draw has happened yet.
- **Pixel readback must be deferred.** On GL, `Draw` already ran, so you *could*
  `glReadPixels` immediately - but on Vulkan nothing has run yet. The one
  correct form is: blit to a readback texture → `EndFrame`/`Submit` →
  `WaitIdle` → read the buffer. That is why screenshot capture is an
  arm-then-collect protocol on `SwapChain` (`RequestCapture` before the frame,
  `ReadBackCapture` after present), used from phase 0 onward.
- **`Transition(texture, before, after)` is a no-op on GL** and a real image
  barrier on Vulkan. It exists so the future render graph emits the same
  sequence on every backend, not because GL needs it.

## 10. One frame, end to end

```cpp
// 1. Acquire.
if (!device.BeginFrame()) { continue; }        // waits on fence frame-N, acquires image

// 2. Advance simulation. CPU only; no GPU resources touched.

// 3. Record.
CommandList& cmd = device.Cmd();

// 3a. Scene pass: opaque/sprite geometry into an RGBA16F target.
cmd.BeginRenderPass(*scenePass);               // binds FBO, sets viewport, clears
cmd.SetPipeline(*spritePipeline);              // program + blend + depth + VAO
cmd.SetBindGroup(0, *frameGroup, {static_cast<std::uint32_t>(frameRange.Offset())});
cmd.SetVertexBuffer(0, ring.GetBuffer(), frameRange.Offset());
cmd.SetIndexBuffer(ring.GetBuffer(), IndexFormat::UInt16, iboOffset);
for (const auto& group : spriteGroups) {
  cmd.SetBindGroup(1, *BindGroupFor(group.texture));   // cached, not created here
  cmd.DrawIndexed(6, 0, 0, group.count, group.firstInstance);
}
cmd.EndRenderPass();                            // invalidates DontCare attachments

// 3b. Lighting pass: fullscreen triangle reading scene color + depth.
cmd.BeginRenderPass(*lightPass);
cmd.SetPipeline(*lightPipeline);
cmd.SetBindGroup(0, *lightUniforms);
cmd.Draw(3);
cmd.EndRenderPass();

// 3c. Composite + UI into the swapchain image (texture == nullptr).
cmd.BeginRenderPass(*compositePass);
cmd.SetPipeline(*compositePipeline);
cmd.SetBindGroup(0, *compositeUniforms);
cmd.Draw(3);
cmd.EndRenderPass();

// 4. Submit and present.
device.EndFrame();                              // GL: present + fence; Vulkan: submit + present + fence
```

`WaitIdle()` is **not** part of the frame: it stalls the CPU until the GPU is
finished, and exists for screenshots, tests, teardown and resize. The per-frame
stall is implicit and bounded - `BeginFrame` waits on the fence of the frame
whose slot is being reused, which is at most `framesInFlight - 1` frames old.

The three passes are recorded back to back. On GL, each `BeginRenderPass` binds
an FBO immediately; on Vulkan, the whole sequence becomes one command buffer and
one submit.

### Where per-frame data lives

```text
RingBuffer (one Buffer, CpuWritable, persistently mapped, framesInFlight slots)
+----------------+----------------+----------------+----------------+
| frame N-1 data | frame N data   | free           | ...            |
+----------------+----------------+----------------+----------------+
                 ^                ^
                 |                +-- Acquire() during frame N, aligned to
                 |                    DeviceInfo::uniformBufferAlignment
                 +-- reclaimed when frame N's slot begins again, i.e. after
                     the fence of the frame that owned it has signalled
```

The rule the implementation uses (single-threaded, write-only): *a slice is
reclaimed when the next frame that owns it begins*. With `framesInFlight = 2`
the buffer must hold two worst-case frames. Never wrap into live data
silently - grow or fail loudly. `RingBufferRange` is a move-only handle; letting
it die releases the reservation, not the memory.

## 11. Resource lifetime and synchronization

The RHI does not have a garbage collector or a deferred-delete queue. Three
simple rules cover every current case:

1. **A resource must outlive every command that references it.** Because
   recording is not execution on Vulkan, "I destroyed it after the draw" is a
   bug there even though GL tolerates it. Keep resources owned by long-lived
   objects (render target, atlas, batch) and rebuild them on resize/reload
   while the device is idle.
2. **Frames in flight must be fence-bounded.** `framesInFlight = 2` means the
   CPU may be one frame ahead of the GPU. `BeginFrame` waits for the fence of
   the frame that used the slot being reused; `EndFrame` inserts a fence after
   present. Without this, the ring buffer would overwrite bytes the GPU is still
   reading.
3. **`Transition` is the only barrier vocabulary.** On GL it does nothing.
   A render pass already implies the transitions for its own attachments; the
   explicit call exists for the cases a pass cannot express (copy to a readback
   texture, sampling a texture that was a previous pass's target).

## 12. What the RHI deliberately is not

| Not included | Why |
|---|---|
| Render graph / pass culling | Separate document; lands on top of the RHI |
| Runtime backend factory | Costs a vtable per resource operation to save a rebuild (D1) |
| Handle/registry based resources | `unique_ptr` + RAII is less code and no dangling ids (D2) |
| Push constants | Vulkan-only; ring-buffer ranges work on all three APIs (D3) |
| GLSL preamble generator, reflection | Four hand-written shaders; valid-for-both GLSL is cheaper than a compiler front-end |
| Material/shader variant system | No variants exist yet |
| Bindless / texture heaps | No consumer yet |
| Memory budgeting and accounting | No budget UI yet; add when there is something to report |
| Thread-safe command recording | Single-threaded renderer |

An abstraction for a need you do not have is a liability you carry until you do.

## 13. What adding Vulkan would take

The intended boundary test: if any of these steps requires editing
`SpriteBatch`, `TextRenderer`, `LightRenderer`, or `Renderer`, the abstraction is
wrong.

1. `engine/src/rhi/vulkan/*` implementing the same `*Impl` classes.
2. A `vulkan` branch in `engine/CMakeLists.txt` that appends those sources and
   defines `CATALYST_RHI_VULKAN`.
3. `DeviceInfo` gains whatever the Vulkan backend reports (limits, memory type
   indices).
4. `ShaderStages` compiles GLSL to SPIR-V (`glslang`) instead of calling
   `glCompileShader`. The interface does not change.
5. `CommandList::Transition` becomes a real image-layout transition instead of a
   no-op.
6. `RenderPass` keeps its description but creates a `VkRenderPass`/dynamic
   rendering setup instead of an FBO. The `DontCare`/`Clear`/`Load` semantics
   already match `loadOp`/`storeOp`.
7. `easy` items that were never free: `SwapChain` must own surface/swapchain
   creation (`DeviceCreateInfo::nativeWindow` already exists for this), and the
   ring buffer must respect `minUniformBufferOffsetAlignment`.

Everything above is inside `engine/src/rhi/`.

## 14. Current status in this repository

| Piece | State |
|---|---|
| Interface headers | written (`engine/include/engine/rhi/`), phase 1 |
| Header boundary check | `rhi_headers_check` CMake target (compile-only, no GL include path) |
| Backend selection | `CATALYST_RHI_BACKEND` option exists but is not yet wired into the target |
| `.cpp` dispatch + GL backend | not written (phases 2-4) |
| Call-site port | not started (phases 5-9) |
| Direct GL outside backend | still everywhere in `engine/src/graphics/` |

File map:

```text
engine/include/engine/rhi/          the contract, backend-neutral
  Enums.hpp            Format, BufferUsage, TextureUsage, ResourceState, ...
  DeviceInfo.hpp       backend name, limits, uniform buffer alignment
  Device.hpp           creation + frame lifecycle
  SwapChain.hpp        present, current image, screenshot capture
  Texture.hpp  Sampler.hpp  Buffer.hpp
  ShaderStages.hpp     vertex+fragment sources
  PipelineState.hpp    blend/depth/raster/input/multisample/vertex layout
  BindGroupLayout.hpp  BindGroup.hpp
  RenderPass.hpp       attachments, load/store
  Pipeline.hpp         immutable compiled state
  CommandList.hpp      recording
  RingBuffer.hpp       per-frame arena

engine/src/rhi/                     dispatch (one .cpp per public class)
engine/src/rhi/gl/                  OpenGL 4.5 backend (private)
engine/src/rhi/vulkan/              later, same shape
```

## 15. Glossary

| Term | Meaning here |
|---|---|
| **Backend** | A concrete graphics API implementation (`gl/`, `vulkan/`) |
| **Device** | The GPU connection: frame lifecycle, resource creation, capabilities |
| **Swapchain** | The rotating set of presentable images; `nullptr` texture means "this image" |
| **Pipeline** | Immutable bundle of program + fixed-function state + vertex input |
| **Bind group** | A set of actual resources bound to numbered shader bindings |
| **Bind group layout** | The shape (numbers/types/stages) a pipeline expects for one set |
| **Render pass** | A description of attachments and what to do on load/store |
| **Command list** | Recorder of draws and state; executed at submit |
| **Frames in flight** | How many frames may be in the GPU queue at once (2) |
| **Ring buffer** | One persistently mapped buffer sliced per frame for per-draw uniforms |
| **Dynamic offset** | `SetBindGroup(set, group, {offset})`: same group, different byte range per draw |
| **pimpl** | Public class holds `unique_ptr<Impl>`; backend supplies `Impl`, no virtuals |
| **Transition** | Declared image state change; no-op on GL, barrier on Vulkan |

---

See [rhi-implementation.md](./rhi-implementation.md) for the decision record
(D1-D8), the phased build order, the erhe reference files, and the pitfalls that
shaped these choices.
