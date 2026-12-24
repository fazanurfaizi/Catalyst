#pragma once

#include <cstddef>
#include <memory>
#include <span>

namespace engine::graphics {

class RingBufferRange {
public:
  RingBufferRange() = default;
  ~RingBufferRange();

  RingBufferRange(const RingBufferRange &) = delete;
  RingBufferRange &operator=(const RingBufferRange &) = delete;

  RingBufferRange(RingBufferRange &&other) noexcept;
  RingBufferRange &operator=(RingBufferRange &&other) noexcept;

  [[nodiscard]] static RingBufferRange Create(std::span<std::byte> bytes,
                                              std::size_t offset);

  [[nodiscard]] std::span<std::byte> Span() const;
  [[nodiscard]] std::size_t Offset() const;
  void Release();

private:
  class Impl;

  explicit RingBufferRange(std::unique_ptr<Impl> impl) noexcept;

  std::unique_ptr<Impl> m_impl;
};

} // namespace engine::graphics
