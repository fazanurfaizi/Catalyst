#include "engine/graphics/gl/gl_command_list.hpp"

#include "engine/graphics/BindGroup.hpp"
#include "engine/graphics/Buffer.hpp"
#include "engine/graphics/Pipeline.hpp"
#include "engine/graphics/RenderPass.hpp"
#include "engine/graphics/Texture.hpp"
#include "engine/graphics/gl/gl_bind_group.hpp"
#include "engine/graphics/gl/gl_buffer.hpp"
#include "engine/graphics/gl/gl_device.hpp"
#include "engine/graphics/gl/gl_pipeline.hpp"
#include "engine/graphics/gl/gl_render_pass.hpp"
#include "engine/utils/Logger.hpp"

#include "glad/gl.h"

#include <cstdint>
#include <cstdlib>
#include <vector>

namespace engine::graphics {

GLCommandList::GLCommandList(GLDevice &device) : m_device(device) {}

void GLCommandList::BeginRenderPass(const RenderPass &pass) {
  if (m_currentPass != nullptr) {
    Logger::Error(
        "[gl/CommandList] BeginRenderPass called while another pass is open");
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

void GLCommandList::Reset() {
  m_currentPass = nullptr;
  m_pipeline = nullptr;
  m_indexType = GL_UNSIGNED_INT;
  m_indexOffset = 0;
}

void GLCommandList::SetPipeline(const Pipeline &pipeline) {
  m_pipeline = &pipeline;
  const_cast<Pipeline &>(pipeline).GetImpl().Apply(*this);
}

void GLCommandList::SetBindGroup(
    [[__maybe_unused__]] std::uint32_t set, const BindGroup &group,
    std::span<const std::uint32_t> dynamicOffsets) {
  const_cast<BindGroup &>(group).GetImpl().Apply(*this, dynamicOffsets);
}

void GLCommandList::SetVertexBuffer(std::uint32_t binding, const Buffer &buffer,
                                    std::uint64_t offset) {
  if (m_pipeline == nullptr) {
    Logger::Error("[gl/CommandList] SetVertexBuffer without a bound pipeline");
    std::abort();
  }

  const PipelineImpl &impl = const_cast<Pipeline *>(m_pipeline)->GetImpl();
  const std::vector<std::uint32_t> &strides =
      impl.CreateInfo().vertexInput.strides;
  if (binding >= strides.size()) {
    Logger::Error(
        "[gl/CommandList] vertex buffer binding %u has no stride (pipeline "
        "'%s' declares %zu)",
        binding, impl.CreateInfo().name.c_str(), strides.size());
    std::abort();
  }

  const std::uint32_t bufferName =
      const_cast<Buffer &>(buffer).GetImpl().Name();
  glVertexArrayVertexBuffer(impl.Vao(), binding, bufferName,
                            static_cast<GLintptr>(offset),
                            static_cast<GLsizei>(strides[binding]));
}

void GLCommandList::SetIndexBuffer(const Buffer &buffer, IndexFormat format,
                                   std::uint64_t offset) {
  if (m_pipeline == nullptr) {
    Logger::Error("[gl/CommandList] SetIndexBuffer without a bound pipeline");
    std::abort();
  }

  const PipelineImpl &impl = const_cast<Pipeline *>(m_pipeline)->GetImpl();
  const std::uint32_t bufferName =
      const_cast<Buffer &>(buffer).GetImpl().Name();
  glVertexArrayElementBuffer(impl.Vao(), bufferName);

  m_indexType =
      format == IndexFormat::UInt16 ? GL_UNSIGNED_SHORT : GL_UNSIGNED_INT;

  m_indexOffset = offset;
}

void GLCommandList::Draw(std::uint32_t vertexCount, std::uint32_t firstVertex) {
  if (m_pipeline == nullptr) {
    Logger::Error("[Graphics:gl/CommandList] Draw without a bound pipeline");
    std::abort();
  }

  const PipelineImpl &impl = const_cast<Pipeline *>(m_pipeline)->GetImpl();
  glDrawArrays(impl.Topology(), static_cast<GLint>(firstVertex),
               static_cast<GLsizei>(vertexCount));
}

void GLCommandList::DrawIndexed(std::uint32_t indexCount,
                                std::uint32_t firstIndex,
                                std::int32_t vertexOffset,
                                std::uint32_t instanceCount,
                                std::uint32_t firstInstance) {
  if (m_pipeline == nullptr) {
    Logger::Error(
        "[Graphics:gl/CommandList] DrawIndexed without a bound pipeline");
    std::abort();
  }

  const PipelineImpl &impl = const_cast<Pipeline *>(m_pipeline)->GetImpl();
  const std::uint64_t indexSize = m_indexType == GL_UNSIGNED_SHORT ? 2u : 4u;
  const std::uint64_t byteOffset =
      m_indexOffset + static_cast<std::uint64_t>(firstIndex) * indexSize;
  const void *indices =
      reinterpret_cast<const void *>(static_cast<std::uintptr_t>(byteOffset));
  const GLsizei instances =
      static_cast<GLsizei>(instanceCount == 0 ? 1 : instanceCount);

  glDrawElementsInstancedBaseVertexBaseInstance(
      impl.Topology(), static_cast<GLsizei>(indexCount), m_indexType, indices,
      instances, vertexOffset, firstInstance);
}

} // namespace engine::graphics
