#include "engine/graphics/gl/gl_command_list.hpp"

#include "engine/graphics/BindGroup.hpp"
#include "engine/graphics/Buffer.hpp"
#include "engine/graphics/Pipeline.hpp"
#include "engine/graphics/RenderPass.hpp"
#include "engine/graphics/Texture.hpp"
#include "engine/graphics/gl/gl_device.hpp"
#include "engine/graphics/gl/gl_render_pass.hpp"
#include "engine/utils/Logger.hpp"

#include "glad/gl.h"

#include <cstdlib>

namespace engine::graphics {

namespace {

[[noreturn]] void NotYetImplemented(const char *method) {
  Logger::Error("[RHI/GL] CommandList::%s is not implemented yet (phase 3)",
                method);
  std::abort();
}

} // namespace

GLCommandList::GLCommandList(GLDevice &device) : m_device(device) {}

void GLCommandList::BeginRenderPass(const RenderPass &pass) {
  if (m_currentPass != nullptr) {
    Logger::Error("[RHI/GL] BeginRenderPass called while another pass is open");
    std::abort();
  }

  m_currentPass = &pass;
  pass.GetImpl().Begin(*this);
}

void GLCommandList::EndRenderPass() {
  if (m_currentPass == nullptr) {
    Logger::Warn("[RHI/GL] EndRenderPass called without an open pass");
    return;
  }

  m_currentPass->GetImpl().End(*this);
  m_currentPass = nullptr;
}

void GLCommandList::SetViewport(std::uint32_t x, std::uint32_t y,
                                std::uint32_t width, std::uint32_t height) {
  glViewport(static_cast<GLint>(x), static_cast<GLint>(y),
             static_cast<GLsizei>(width), static_cast<GLsizei>(height));
}

void GLCommandList::SetScissor(std::int32_t x, std::int32_t y,
                               std::uint32_t width, std::uint32_t height) {
  glScissor(x, y, static_cast<GLsizei>(width), static_cast<GLsizei>(height));
}

void GLCommandList::Transition([[__maybe_unused__]] Texture &texture,
                               [[__maybe_unused__]] ResourceState before,
                               [[__maybe_unused__]] ResourceState after) {
  // No-op on GL; framebuffer writes and texture reads are ordered within one
  // context. The call exists so the render graph can emit the same sequence on
  // every backend (plan pitfall 7).
}

void GLCommandList::Reset() { m_currentPass = nullptr; }

void GLCommandList::SetPipeline([[__maybe_unused__]] const Pipeline &pipeline) {
  NotYetImplemented("SetPipeline");
}

void GLCommandList::SetBindGroup(
    [[__maybe_unused__]] std::uint32_t set,
    [[__maybe_unused__]] const BindGroup &group,
    [[__maybe_unused__]] std::span<const std::uint32_t> dynamicOffsets) {
  NotYetImplemented("SetBindGroup");
}

void GLCommandList::SetVertexBuffer([[__maybe_unused__]] std::uint32_t binding,
                                    [[__maybe_unused__]] const Buffer &buffer,
                                    [[__maybe_unused__]] std::uint64_t offset) {
  NotYetImplemented("SetVertexBuffer");
}

void GLCommandList::SetIndexBuffer([[__maybe_unused__]] const Buffer &buffer,
                                   [[__maybe_unused__]] IndexFormat format,
                                   [[__maybe_unused__]] std::uint64_t offset) {
  NotYetImplemented("SetIndexBuffer");
}

void GLCommandList::Draw([[__maybe_unused__]] std::uint32_t vertexCount,
                         [[__maybe_unused__]] std::uint32_t firstVertex) {
  NotYetImplemented("Draw");
}

void GLCommandList::DrawIndexed(
    [[__maybe_unused__]] std::uint32_t indexCount,
    [[__maybe_unused__]] std::uint32_t firstIndex,
    [[__maybe_unused__]] std::int32_t vertexOffset,
    [[__maybe_unused__]] std::uint32_t instanceCount,
    [[__maybe_unused__]] std::uint32_t firstInstance) {
  NotYetImplemented("DrawIndexed");
}

} // namespace engine::graphics
