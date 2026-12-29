#include "engine/graphics/gl/gl_bind_group.hpp"

#include "engine/graphics/Buffer.hpp"
#include "engine/graphics/Sampler.hpp"
#include "engine/graphics/Texture.hpp"
#include "engine/graphics/gl/gl_bind_group_layout.hpp"
#include "engine/graphics/gl/gl_buffer.hpp"
#include "engine/graphics/gl/gl_sampler.hpp"
#include "engine/graphics/gl/gl_texture.hpp"
#include "engine/utils/Logger.hpp"

#include "glad/gl.h"

#include <cstddef>
#include <cstdlib>

namespace engine::graphics {

namespace {

[[nodiscard]] const BindGroupLayoutBinding *
FindLayoutBinding(const BindGroupLayoutCreateInfo &layout,
                  const std::uint32_t binding) {
  for (const auto &candidate : layout.bindings) {
    if (candidate.binding == binding) {
      return &candidate;
    }
  }
  return nullptr;
}

} // namespace

BindGroupImpl::BindGroupImpl(Device &, const BindGroupCreateInfo &createInfo) {
  if (createInfo.layout == nullptr) {
    Logger::Error("[gl/BindGroup] bind group '%s' has no layout",
                  createInfo.debugName != nullptr ? createInfo.debugName
                                                  : "<unnamed>");
    std::abort();
  }

  const auto &layout =
      const_cast<BindGroupLayout *>(createInfo.layout)->GetImpl().Description();

  m_entries.reserve(createInfo.entries.size());
  for (const auto &entry : createInfo.entries) {
    const auto *binding = FindLayoutBinding(layout, entry.binding);
    if (binding == nullptr) {
      Logger::Error(
          "[gl/BindGroup] bind group '%s' entry %u is not in the layout",
          createInfo.debugName != nullptr ? createInfo.debugName : "<unnamed>",
          entry.binding);
      std::abort();
    }

    Entry resolved;
    resolved.binding = entry.binding;
    resolved.type = binding->type;
    resolved.dynamicOffset = binding->dynamicOffset;
    resolved.buffer = entry.buffer;
    resolved.offset = entry.offset;
    resolved.size = entry.size;
    resolved.texture = entry.texture;
    resolved.sampler = entry.sampler;
    m_entries.push_back(resolved);
  }
}

void BindGroupImpl::Apply(CommandList &,
                          std::span<const std::uint32_t> dynamicOffsets) const {
  std::size_t dynamicIndex = 0;
  for (const auto &entry : m_entries) {
    std::size_t offset = entry.offset;

    if (entry.type == BindingType::SampledImage) {
      if (entry.texture == nullptr) {
        Logger::Error("[gl/BindGroup] sampled image binding %u has no texture",
                      entry.binding);
        std::abort();
      }
      const GLuint textureName =
          const_cast<Texture *>(entry.texture)->GetImpl().GlHandle().GlName();
      glBindTextureUnit(entry.binding, textureName);
      if (entry.sampler != nullptr) {
        const GLuint samplerName =
            const_cast<Sampler *>(entry.sampler)->GetImpl().GlName();
        glBindSampler(entry.binding, samplerName);
      }
      continue;
    }

    if (entry.buffer == nullptr) {
      Logger::Error("[gl/BindGroup] buffer binding %u has no buffer",
                    entry.binding);
      std::abort();
    }

    if (entry.dynamicOffset) {
      if (dynamicIndex >= dynamicOffsets.size()) {
        Logger::Error("[gl/BindGroup] binding %u needs dynamic offset %zu, "
                      "only %zu supplied",
                      entry.binding, dynamicIndex, dynamicOffsets.size());
        std::abort();
      }
      offset += dynamicOffsets[dynamicIndex++];
    }

    Buffer *buffer = const_cast<Buffer *>(entry.buffer);
    const std::uint32_t bufferName = buffer->GetImpl().Name();
    const std::size_t size =
        entry.size != 0 ? entry.size : buffer->Capacity() - offset;

    const GLenum target = entry.type == BindingType::StorageBuffer
                              ? GL_SHADER_STORAGE_BUFFER
                              : GL_UNIFORM_BUFFER;
    glBindBufferRange(target, entry.binding, bufferName,
                      static_cast<GLintptr>(offset),
                      static_cast<GLsizeiptr>(size));
  }
}

} // namespace engine::graphics
