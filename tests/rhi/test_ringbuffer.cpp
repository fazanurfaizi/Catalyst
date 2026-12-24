#include "test_harness.hpp"

#include "engine/graphics/Buffer.hpp"
#include "engine/graphics/Device.hpp"
#include "engine/graphics/RingBuffer.hpp"
#include "engine/platform/Window.hpp"

#include <GLFW/glfw3.h>
#include <glad/gl.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <span>
#include <utility>

namespace {

[[nodiscard]] std::size_t AlignUpForTest(std::size_t value,
                                         std::size_t alignment) {
  if (alignment <= 1) {
    return value;
  }
  const std::size_t remainder = value % alignment;
  return remainder == 0 ? value : value + (alignment - remainder);
}

[[nodiscard]] std::uint8_t ReadByteAt(engine::graphics::Buffer &buffer,
                                      std::size_t offset) {
  const std::span<std::byte> mapped = buffer.Map();
  if (offset >= mapped.size()) {
    return 0;
  }
  return static_cast<std::uint8_t>(mapped[offset]);
}

} // namespace

void RunRingBufferTests() {
  engine::platform::WindowConfig windowConfig;
  windowConfig.title = "rhi-ringbuffer-test";
  windowConfig.width = 64;
  windowConfig.height = 64;
  windowConfig.resizable = false;
  windowConfig.fullscreen = false;

  auto window = engine::platform::Window::Create(windowConfig);
  CHECK(window != nullptr);
  if (window == nullptr) {
    return;
  }

  CHECK(gladLoadGL(glfwGetProcAddress) != 0);

  engine::graphics::DeviceCreateInfo deviceInfo;
  deviceInfo.nativeWindow = window->GlfwHandle();
  deviceInfo.framesInFlight = 2;
  deviceInfo.vsync = false;

  auto device = engine::graphics::Device::Create(deviceInfo);
  CHECK(device != nullptr);
  if (device == nullptr) {
    return;
  }

  const std::size_t alignment =
      std::max<std::size_t>(1, device->Info().uniformBufferAlignment);
  const std::size_t framesInFlight =
      std::max<std::uint32_t>(1, device->FramesInFlight());
  const std::size_t slotBudget = 2048;

  engine::graphics::RingBufferCreateInfo ringInfo;
  ringInfo.size = framesInFlight * slotBudget;
  ringInfo.debugName = "test_ring_buffer";

  engine::graphics::RingBuffer ring(*device, ringInfo);

  CHECK(ring.Capacity() == framesInFlight * slotBudget);
  const std::size_t slotSize = (ring.Capacity() / framesInFlight) -
                               ((ring.Capacity() / framesInFlight) % alignment);
  CHECK(slotSize >= 1024);
  CHECK(slotSize % alignment == 0);

  CHECK(device->BeginFrame());
  CHECK(device->FrameIndex() == 0);

  auto first = ring.Acquire(100, 0);
  CHECK(first.Span().size() == 100);
  CHECK(first.Offset() == 0);
  CHECK(first.Offset() % alignment == 0);

  // The returned span must point directly into the mapped buffer.
  std::fill(first.Span().begin(), first.Span().end(), std::byte{0xAB});
  CHECK(ReadByteAt(ring.GetBuffer(), first.Offset()) == 0xAB);
  CHECK(ReadByteAt(ring.GetBuffer(), first.Offset() + 99) == 0xAB);

  auto second = ring.Acquire(64, 0);
  const std::size_t expectedSecond = AlignUpForTest(100, alignment);
  CHECK(second.Offset() == expectedSecond);
  CHECK(second.Offset() >= first.Offset() + first.Span().size());
  CHECK(second.Offset() % alignment == 0);
  CHECK(second.Span().size() == 64);
  std::fill(second.Span().begin(), second.Span().end(), std::byte{0xCD});
  CHECK(ReadByteAt(ring.GetBuffer(), second.Offset()) == 0xCD);

  // Caller-requested alignment larger than the device alignment is honoured.
  auto aligned = ring.Acquire(32, 1024);
  CHECK(aligned.Offset() % 1024 == 0);
  CHECK(aligned.Offset() >= second.Offset() + second.Span().size());
  CHECK(aligned.Span().size() == 32);

  // Move-only range handle.
  std::fill(aligned.Span().begin(), aligned.Span().end(), std::byte{0xEF});
  const std::size_t alignedOffset = aligned.Offset();
  engine::graphics::RingBufferRange moved = std::move(aligned);
  CHECK(aligned.Span().empty());
  CHECK(aligned.Offset() == 0);
  CHECK(moved.Offset() == alignedOffset);
  CHECK(moved.Span().size() == 32);

  // Release detaches the handle without touching buffer memory.
  moved.Release();
  CHECK(moved.Span().empty());
  CHECK(moved.Offset() == 0);
  CHECK(ReadByteAt(ring.GetBuffer(), alignedOffset) == 0xEF);

  device->EndFrame();
  ring.OnFrameCompleted(0);

  // ---- Frame 1: uses the second slot, leaves frame 0's bytes untouched -----
  CHECK(device->BeginFrame());
  CHECK(device->FrameIndex() == 1);

  auto frameOne = ring.Acquire(100, 0);
  CHECK(frameOne.Offset() >= slotSize);
  CHECK(frameOne.Offset() < 2 * slotSize);
  CHECK(frameOne.Offset() % alignment == 0);
  CHECK(frameOne.Span().size() == 100);
  std::fill(frameOne.Span().begin(), frameOne.Span().end(), std::byte{0x11});
  CHECK(ReadByteAt(ring.GetBuffer(), frameOne.Offset()) == 0x11);

  // Frame 0's slot is still intact while frame 1 is being recorded.
  CHECK(ReadByteAt(ring.GetBuffer(), first.Offset()) == 0xAB);
  CHECK(ReadByteAt(ring.GetBuffer(), second.Offset()) == 0xCD);

  device->EndFrame();
  ring.OnFrameCompleted(1);

  // ---- Frame 2: reuses slot 0 from offset 0, frame 1 data still intact -----
  CHECK(device->BeginFrame());
  CHECK(device->FrameIndex() == 2);

  auto frameTwo = ring.Acquire(100, 0);
  CHECK(frameTwo.Offset() == 0);
  CHECK(frameTwo.Span().size() == 100);
  std::fill(frameTwo.Span().begin(), frameTwo.Span().end(), std::byte{0x22});
  CHECK(ReadByteAt(ring.GetBuffer(), frameTwo.Offset()) == 0x22);
  CHECK(ReadByteAt(ring.GetBuffer(), frameOne.Offset()) == 0x11);

  device->EndFrame();
  ring.OnFrameCompleted(2);

}
