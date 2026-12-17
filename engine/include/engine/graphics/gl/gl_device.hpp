#pragma once

#include "engine/graphics/Device.hpp"

#include "glad/gl.h"

#include <array>
#include <cstdint>
#include <memory>
#include <string>

namespace engine::graphics {

class GLCommandList;

// The OpenGL backend's Device. It does not create the GL context: Window
// already does that, and GLDevice verifies a context is current at
// construction.
//
// Frame lifecycle (phase 2):
//   BeginFrame -> sync tracked extent, wait the fence of the slot being reused,
//                 reset the command list. Returns false when the window is
//                 minimised (zero framebuffer extent).
//   EndFrame   -> present, insert a fence for this frame, advance the frame
//                 index.
class GLDevice final : public Device {
public:
  explicit GLDevice(const DeviceCreateInfo &createInfo);
  ~GLDevice() override;

  GLDevice(const GLDevice &) = delete;
  GLDevice &operator=(const GLDevice &) = delete;

  bool BeginFrame() override;

  void EndFrame() override;

  void WaitIdle() override;

  [[nodiscard]] std::uint64_t FrameIndex() const override {
    return m_frameIndex;
  }

  [[nodiscard]] std::uint32_t FramesInFlight() const override {
    return m_framesInFlight;
  }

  [[nodiscard]] CommandList &Cmd() override;

  [[nodiscard]] SwapChain &GetSwapChain() override { return *m_swapChain; }

  [[nodiscard]] const DeviceInfo &Info() const override { return m_info; }

  std::unique_ptr<SwapChain> CreateSwapChain(void *nativeWindow) override;
  std::unique_ptr<Texture>
  CreateTexture(const class TextureCreateInfo &) override;
  std::unique_ptr<Sampler>
  CreateSampler(const class SamplerCreateInfo &) override;
  std::unique_ptr<Buffer> CreateBuffer(const class BufferCreateInfo &) override;
  std::unique_ptr<ShaderStages>
  CreateShaderStages(const class ShaderStagesCreateInfo &) override;
  std::unique_ptr<BindGroupLayout>
  CreateBindGroupLayout(const class BindGroupLayoutCreateInfo &) override;
  std::unique_ptr<BindGroup>
  CreateBindGroup(const class BindGroupCreateInfo &) override;
  std::unique_ptr<Pipeline>
  CreatePipeline(const class PipelineCreateInfo &) override;
  std::unique_ptr<RenderPass>
  CreateRenderPass(const class RenderPassDescription &) override;

  // Backend-internal: the fence array is bounded, so frames in flight is
  // clamped.
  static constexpr std::uint32_t kMaxFramesInFlight{3};

private:
  void QueryInfo();

  // Waits on (and deletes) the fence recorded for this frame slot, if any.
  void WaitForFrameSlot(std::uint64_t frameIndex);

  void *m_nativeWindow{nullptr};
  std::string m_backendName;
  std::uint64_t m_frameIndex{0};
  std::uint32_t m_framesInFlight{2};
  DeviceInfo m_info;
  std::unique_ptr<GLCommandList> m_commandList;
  std::unique_ptr<SwapChain> m_swapChain;
  std::array<GLsync, kMaxFramesInFlight> m_frameFences{};
};

} // namespace engine::graphics
