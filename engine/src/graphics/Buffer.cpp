#include "engine/graphics/Buffer.hpp"

#if defined(CATALYST_RHI_GL)
#include "engine/graphics/gl/gl_buffer.hpp"
#elif defined(CATALYST_RHI_VK)
// #include "engine/rhi/vk/vk_buffer.hpp"
#else
#error "No RHI backend selected: define CATALYST_RHI_GL or CATALYST_RHI_VULKAN"
#endif

namespace engine::graphics {

Buffer::Buffer(Device &device, const BufferCreateInfo &createInfo)
    : m_impl{std::make_unique<BufferImpl>(device, createInfo)} {}

Buffer::~Buffer() = default;

void Buffer::SetData(std::size_t offset, std::size_t size, const void *data) {
  m_impl->Upload(offset, size, data);
}

std::span<std::byte> Buffer::Map() { return m_impl->Map(); }

void Buffer::Flush(std::size_t offset, std::size_t size) { m_impl->FlushBytes(offset, size); }

std::size_t Buffer::Capacity() const { return m_impl->CapacityByteCount(); }

BufferImpl &Buffer::GetImpl() { return *m_impl; }

} // namespace engine::graphics
