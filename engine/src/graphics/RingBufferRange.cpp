#include "engine/graphics/RingBufferRange.hpp"

#include <cstddef>
#include <cstdlib>
#include <memory>
#include <span>
#include <utility>

namespace engine::graphics {

class RingBufferRange::Impl {
public:
  Impl(std::span<std::byte> bytes, std::size_t offset) noexcept
      : bytes{bytes}, offset{offset} {}

  std::span<std::byte> bytes;
  std::size_t offset{0};
};

RingBufferRange::RingBufferRange(std::unique_ptr<Impl> impl) noexcept
    : m_impl{std::move(impl)} {}

RingBufferRange::~RingBufferRange() = default;

RingBufferRange::RingBufferRange(RingBufferRange &&other) noexcept
    : m_impl{std::move(other.m_impl)} {}

RingBufferRange &
RingBufferRange::operator=(RingBufferRange &&other) noexcept = default;

RingBufferRange RingBufferRange::Create(std::span<std::byte> bytes,
                                        std::size_t offset) {
  return RingBufferRange{std::make_unique<Impl>(bytes, offset)};
}

std::span<std::byte> RingBufferRange::Span() const {
  return m_impl != nullptr ? m_impl->bytes : std::span<std::byte>{};
}

std::size_t RingBufferRange::Offset() const {
  return m_impl != nullptr ? m_impl->offset : 0;
}

void RingBufferRange::Release() { m_impl.reset(); }

} // namespace engine::graphics
