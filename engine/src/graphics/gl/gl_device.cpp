#include "engine/graphics/gl/gl_device.hpp"

#include "engine/graphics/BindGroup.hpp"
#include "engine/graphics/BindGroupLayout.hpp"
#include "engine/graphics/Buffer.hpp"
#include "engine/graphics/Pipeline.hpp"
#include "engine/graphics/RenderPass.hpp"
#include "engine/graphics/Sampler.hpp"
#include "engine/graphics/ShaderStages.hpp"
#include "engine/graphics/Texture.hpp"
#include "engine/graphics/gl/gl_command_list.hpp"
#include "engine/graphics/gl/gl_swapchain.hpp"
#include "engine/utils/Logger.hpp"

#include "GLFW/glfw3.h"
#include "glad/gl.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <string>

namespace engine::graphics {

GLDevice::GLDevice(const DeviceCreateInfo &createInfo)
    : m_nativeWindow(createInfo.nativeWindow),
      m_framesInFlight(std::clamp(createInfo.framesInFlight, 1u, kMaxFramesInFlight)) {

  if (!gladLoadGL(glfwGetProcAddress)) {
    Logger::Error("gladLoadGL failed");
    return;
  }

  if (glGetString(GL_VERSION) == nullptr) {
    Logger::Error("[gl/Device] no current OpenGL context; create and make the "
                  "window current first");
    std::abort();
  }

  QueryInfo();

  Logger::Info("[gl/Device] %s | uniformBUfferAlignment=%u maxColorAttachments=%u "
               "framesInFlight=%u",
               m_backendName.c_str(), m_info.uniformBufferAlignment, m_info.maxColorAttachments,
               m_framesInFlight);

  m_swapChain = std::make_unique<GLSwapChain>(*this, m_nativeWindow);
  m_commandList = std::make_unique<GLCommandList>(*this);
}

GLDevice::~GLDevice() {
  WaitIdle();
  m_commandList.reset();
  m_swapChain.reset();
}

void GLDevice::QueryInfo() {
  const GLubyte *version = glGetString(GL_VERSION);
  const char *versionText =
      version != nullptr ? reinterpret_cast<const char *>(version) : "unknown";
  m_backendName = std::string("OpenGL ") + versionText;

  GLint uniformAlignment = 0;
  glGetIntegerv(GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT, &uniformAlignment);
  GLint maxColorAttachments = 0;
  glGetIntegerv(GL_MAX_COLOR_ATTACHMENTS, &maxColorAttachments);

  GLint maxTextureSize = 0;
  glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxTextureSize);

  m_info.backendName = m_backendName;
  m_info.uniformBufferAlignment =
      static_cast<std::uint32_t>(uniformAlignment > 0 ? uniformAlignment : 1);
  m_info.uniformBufferBindingAlignment = m_info.uniformBufferAlignment;
  m_info.maxColorAttachments =
      static_cast<std::uint32_t>(maxColorAttachments > 0 ? maxColorAttachments : 1);
  m_info.maxTextureSize = static_cast<std::uint32_t>(maxTextureSize);
  m_info.supportsBaseInstance = true;
  m_info.supportsDynamicRendering = false;
}

bool GLDevice::BeginFrame() {
  static_cast<GLSwapChain *>(m_swapChain.get())->SyncExtent();
  if (m_swapChain->Width() == 0 || m_swapChain->Height() == 0) {
    return false;
  }

  WaitForFrameSlot(m_frameIndex);

  m_commandList->Reset();
  return true;
}

void GLDevice::EndFrame() {
  m_swapChain->Present();

  const std::size_t slot =
      static_cast<std::size_t>(m_frameIndex % static_cast<std::uint64_t>(m_framesInFlight));

  if (m_frameFences[slot] != nullptr) {
    Logger::Warn("[gl/Device] Stale fence in slot %zu at EndFrame; waiting", slot);
    WaitForFrameSlot(m_frameIndex);
  }

  GLsync fence = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
  if (fence == nullptr) {
    Logger::Error("[gl/Device] glFenceSync failed");
    std::abort();
  }

  m_frameFences[slot] = fence;
  glFlush();

  ++m_frameIndex;
}

void GLDevice::WaitIdle() {
  glFinish();
  for (auto &fence : m_frameFences) {
    if (fence != nullptr) {
      glDeleteSync(fence);
      fence = nullptr;
    }
  }
}

CommandList &GLDevice::Cmd() { return *m_commandList; }

void GLDevice::WaitForFrameSlot(std::uint64_t frameIndex) {
  const std::size_t slot =
      static_cast<std::size_t>(frameIndex % static_cast<std::uint64_t>(m_framesInFlight));
  GLsync &fence = m_frameFences[slot];
  if (fence == nullptr) {
    return;
  }

  constexpr GLuint64 kTimeoutNs = 1'000'000'000ull;
  constexpr int kMaxAttempts = 3;
  for (int attempt = 0; attempt < kMaxAttempts; ++attempt) {
    const GLenum result = glClientWaitSync(fence, GL_SYNC_FLUSH_COMMANDS_BIT, kTimeoutNs);
    if (result == GL_ALREADY_SIGNALED || result == GL_CONDITION_SATISFIED) {
      glDeleteSync(fence);
      fence = nullptr;
      return;
    }
    if (result == GL_TIMEOUT_EXPIRED) {
      continue;
    }
    Logger::Error("[gl/Device] glClientWaitSync failed (0x%04x)", result);
    break;
  }

  Logger::Error("[gl/Device] fence wait timed out for frame %llu slot %zu",
                static_cast<unsigned long long>(frameIndex), slot);
  std::abort();
}

std::unique_ptr<SwapChain> GLDevice::CreateSwapChain(void *nativeWindow) {
  return std::make_unique<GLSwapChain>(*this, nativeWindow);
}

std::unique_ptr<Texture> GLDevice::CreateTexture(const TextureCreateInfo &createInfo) {
  return std::make_unique<Texture>(*this, createInfo);
}

std::unique_ptr<Sampler> GLDevice::CreateSampler(const SamplerCreateInfo &createInfo) {
  return std::make_unique<Sampler>(*this, createInfo);
}

std::unique_ptr<Buffer> GLDevice::CreateBuffer(const BufferCreateInfo &createInfo) {
  return std::make_unique<Buffer>(*this, createInfo);
}

std::unique_ptr<ShaderStages>
GLDevice::CreateShaderStages(const ShaderStagesCreateInfo &createInfo) {
  return std::make_unique<ShaderStages>(*this, createInfo);
}

std::unique_ptr<BindGroupLayout>
GLDevice::CreateBindGroupLayout(const BindGroupLayoutCreateInfo &createInfo) {
  return std::make_unique<BindGroupLayout>(*this, createInfo);
}

std::unique_ptr<BindGroup> GLDevice::CreateBindGroup(const BindGroupCreateInfo &createInfo) {
  return std::make_unique<BindGroup>(*this, createInfo);
}

std::unique_ptr<Pipeline> GLDevice::CreatePipeline(const PipelineCreateInfo &createInfo) {
  return std::make_unique<Pipeline>(*this, createInfo);
}

std::unique_ptr<RenderPass> GLDevice::CreateRenderPass(const RenderPassDescription &description) {
  return std::make_unique<RenderPass>(*this, description);
}

} // namespace engine::graphics
