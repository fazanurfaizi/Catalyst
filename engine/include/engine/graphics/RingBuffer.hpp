#pragma once

#include "engine/graphics/Enums.hpp"
#include "engine/graphics/RingBufferRange.hpp"
#include <cstddef>
#include <cstdint>
#include <memory>

namespace engine::graphics {

class Buffer;
class Device;

class RingBufferCreateInfo {
public:
  std::size_t size{4u * 1024u * 1024u};
  BufferUsage usage{BufferUsage::Uniform | BufferUsage::CpuWritable};
  const char *debugName{nullptr};
};

class RingBuffer {
public:
  RingBuffer(Device &device, const RingBufferCreateInfo &createInfo);
  ~RingBuffer();

  [[nodiscard]] RingBufferRange Acquire(std::size_t size, std::size_t alignment);
  [[nodiscard]] Buffer &GetBuffer();
  [[nodiscard]] std::size_t Capacity() const;

  // Called once per completed frame with the frame index that just finished
  void OnFrameCompleted(std::uint64_t frameIndex);

private:
  class Impl;
  std::unique_ptr<Impl> m_impl;
};

} // namespace engine::graphics
