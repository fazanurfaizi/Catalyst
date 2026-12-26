#include "engine/graphics/RingBuffer.hpp"

#include "engine/graphics/Buffer.hpp"
#include "engine/graphics/Device.hpp"
#include "engine/graphics/RingBufferRange.hpp"
#include "engine/utils/Logger.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <memory>
#include <span>
#include <vector>

namespace engine::graphics {

namespace {

constexpr std::uint64_t kNoFrame = std::numeric_limits<std::uint64_t>::max();

[[nodiscard]] bool AlignUp(std::size_t value, std::size_t alignment, std::size_t &out) noexcept {
  if (alignment <= 1) {
    out = value;
    return true;
  }

  const std::size_t remainder = value % alignment;
  if (remainder == 0) {
    out = value;
    return true;
  }

  const std::size_t padding = alignment - remainder;
  if (value > std::numeric_limits<std::size_t>::max() - padding) {
    return false;
  }

  out = value + padding;
  return true;
}

} // namespace

class RingBuffer::Impl {
public:
  struct Slot {
    std::uint64_t frameIndex{kNoFrame};
    std::size_t cursor{0};
  };

  Impl(Device &device, const RingBufferCreateInfo &createInfo) : m_device{device} {
    const std::size_t requestedSize = createInfo.size;
    if (requestedSize == 0) {
      Logger::Error("[graphics/RingBuffer] cannot create a ring with buffer size 0");
      std::abort();
    }

    m_alignment = std::max<std::size_t>(1, device.Info().uniformBufferAlignment);

    BufferCreateInfo bufferInfo;
    bufferInfo.capacity = requestedSize;
    bufferInfo.usage = BufferUsage::Uniform | BufferUsage::CpuWritable;
    bufferInfo.debugName = createInfo.debugName;
    m_buffer = device.CreateBuffer(bufferInfo);
    if (m_buffer == nullptr) {
      Logger::Error("[graphics/RingBuffer] Device::CreateBuffer returned null");
      std::abort();
    }

    const auto capacity = m_buffer->Capacity();
    m_framesInFlight = std::max<std::uint32_t>(1, device.FramesInFlight());

    // Partition the storage into one region per in-flight frame. Each region
    // is aligned down to the device's uniform-buffer offset alignment so every
    // slot start is a legal dynamic-offset base.
    m_slotSize = capacity / static_cast<std::size_t>(m_framesInFlight);
    m_slotSize -= m_slotSize % m_alignment;
    if (m_slotSize == 0) {
      Logger::Error("[graphics/RingBuffer] capacity %zu is too small for %u "
                    "frames in flight at alignment %zu",
                    capacity, m_framesInFlight, m_alignment);
      std::abort();
    }

    m_slots.resize(m_framesInFlight);
    for (std::size_t index = 0; index < m_slots.size(); ++index) {
      m_slots[index].frameIndex = kNoFrame;
      m_slots[index].cursor = index * m_slotSize;
    }

    Logger::Info("[graphics/RingBuffer] capacity=%zu framesInFlight=%u slotSize=%zu "
                 "alignment=%zu",
                 capacity, m_framesInFlight, m_slotSize, m_alignment);
  }

  [[nodiscard]] RingBufferRange Acquire(std::size_t size, std::size_t alignment) {
    const std::uint64_t frame = m_device.FrameIndex();
    const std::size_t slotIndex = static_cast<std::size_t>(frame % m_framesInFlight);
    Slot &slot = m_slots[slotIndex];

    // Fist Acquire in this frame for this slot: reclaim the region. With
    // framesInFlight slots, the previous owner is frame - framesInFlight, which
    // Device::BeginFrame has already waited on via its fence.
    if (slot.frameIndex != frame) {
      slot.frameIndex = frame;
      slot.cursor = slotIndex * m_slotSize;
    }

    const std::size_t slotStart = slotIndex * m_slotSize;
    const std::size_t slotEnd = slotStart + m_slotSize;

    const std::size_t requestedAlignment = alignment == 0 ? m_alignment : alignment;
    const std::size_t effectiveAlignment = std::max(requestedAlignment, m_alignment);

    std::size_t offset = 0;
    if (!AlignUp(slot.cursor, effectiveAlignment, offset)) {
      Logger::Error("[graphics/RingBuffer] alignment overflow in frame %llu slot %zu "
                    "(cursor=%zu alignment=%zu)",
                    static_cast<unsigned long long>(frame), slotIndex, slot.cursor,
                    effectiveAlignment);
      std::abort();
    }

    if (offset > slotEnd || size > slotEnd - offset) {
      Logger::Error("[graphics/RingBuffer] allocation of %zu bytes at offset %zu "
                    "exceeds slot end %zu in frame %llu slot %zu "
                    "(cursor=%zu alignment=%zu)",
                    size, offset, slotEnd, static_cast<unsigned long long>(frame), slotIndex,
                    slot.cursor, effectiveAlignment);
      std::abort();
    }

    slot.cursor = offset + size;

    std::span<std::byte> mapped = m_buffer->Map();
    if (mapped.size() < slot.cursor) {
      Logger::Error("[graphics/RingBuffer] mapped span (%zu bytes) is smaller than range "
                    "[%zu, %zu]",
                    mapped.size(), offset, slot.cursor);
      std::abort();
    }

    return RingBufferRange::Create(mapped.subspan(offset, size), offset);
  }

  void OnFrameCompleted(std::uint64_t frameIndex) {
    const std::size_t slotIndex = static_cast<std::size_t>(frameIndex % m_framesInFlight);
    Slot &slot = m_slots[slotIndex];
    if (slot.frameIndex != frameIndex) {
      return;
    }

    slot.frameIndex = kNoFrame;
    slot.cursor = slotIndex * m_slotSize;
  }

  Device &m_device;
  std::unique_ptr<Buffer> m_buffer;
  std::uint32_t m_framesInFlight{1};
  std::size_t m_alignment{1};
  std::size_t m_slotSize{0};
  std::vector<Slot> m_slots;
};

RingBuffer::RingBuffer(Device &device, const RingBufferCreateInfo &createInfo)
    : m_impl{std::make_unique<Impl>(device, createInfo)} {}

RingBuffer::~RingBuffer() = default;

RingBufferRange RingBuffer::Acquire(std::size_t size, std::size_t alignment) {
  return m_impl->Acquire(size, alignment);
}

Buffer &RingBuffer::GetBuffer() { return *m_impl->m_buffer; }

std::size_t RingBuffer::Capacity() const { return m_impl->m_buffer->Capacity(); }

void RingBuffer::OnFrameCompleted(std::uint64_t frameIndex) {
  m_impl->OnFrameCompleted(frameIndex);
}

} // namespace engine::graphics
