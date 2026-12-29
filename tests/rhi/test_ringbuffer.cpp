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

[[nodiscard]] std::size_t AlignUpForTest(std::size_t value, std::size_t alignment) {
  if (alignment <= 1) {
    return value;
  }
  const std::size_t remainder = value % alignment;
  return remainder == 0 ? value : value + (alignment - remainder);
}

[[nodiscard]] std::uint8_t ReadByteAt(engine::graphics::Buffer &buffer, std::size_t offset) {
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

  const std::size_t alignment = std::max<std::size_t>(1, device->Info().uniformBufferAlignment);
  const std::size_t framesInFlight = std::max<std::uint32_t>(1, device->FramesInFlight());
  const std::size_t slotBudget = 2048;

  engine::graphics::RingBufferCreateInfo ringInfo;
  ringInfo.size = framesInFlight * slotBudget;
  ringInfo.debugName = "test_ring_buffer";

  engine::graphics::RingBuffer ring(*device, ringInfo);

  CHECK(ring.Capacity() == framesInFlight * slotBudget);
  const std::size_t slotSize =
      (ring.Capacity() / framesInFlight) - ((ring.Capacity() / framesInFlight) % alignment);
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

  engine::graphics::DeviceCreateInfo info3;
  info3.nativeWindow = window->GlfwHandle();
  info3.framesInFlight = 3;
  info3.vsync = false;

  auto device3 = engine::graphics::Device::Create(info3);
  CHECK(device3 != nullptr);
  if (device3 == nullptr) {
    return;
  }

  constexpr std::size_t kSlotBudget3 = 1024;
  const std::size_t frames3 = std::max<std::uint32_t>(1, device3->FramesInFlight());
  CHECK(frames3 == 3);

  engine::graphics::RingBufferCreateInfo ringInfo3;
  ringInfo3.size = frames3 * kSlotBudget3;
  ringInfo3.debugName = "test_ring_buffer_3";

  engine::graphics::RingBuffer ring3(*device3, ringInfo3);

  const std::size_t slotSize3 =
      (ring3.Capacity() / frames3) - ((ring3.Capacity() / frames3) % alignment);
  CHECK(slotSize3 >= 128);

  std::size_t offsets3[3] = {};
  for (std::uint64_t frame = 0; frame < 3; ++frame) {
    CHECK(device3->BeginFrame());
    CHECK(device3->FrameIndex() == frame);

    auto range = ring3.Acquire(128, 0);
    offsets3[static_cast<std::size_t>(frame)] = range.Offset();
    CHECK(range.Offset() >= frame * slotSize3);
    CHECK(range.Offset() + range.Span().size() <= (frame + 1) * slotSize3);
    CHECK(range.Offset() % alignment == 0);

    const auto value = static_cast<std::byte>(0x30u + static_cast<unsigned>(frame));
    std::fill(range.Span().begin(), range.Span().end(), value);

    device3->EndFrame();
    ring3.OnFrameCompleted(frame);
  }

  // Frames 0, 1, 2 occupy disjoint slots.
  CHECK(offsets3[0] < slotSize3);
  CHECK(offsets3[1] >= slotSize3 && offsets3[1] < 2 * slotSize3);
  CHECK(offsets3[2] >= 2 * slotSize3 && offsets3[2] < 3 * slotSize3);

  // Frame 3 waits on the frame-0 fence in BeginFrame, then reuses slot 0.
  CHECK(device3->BeginFrame());
  CHECK(device3->FrameIndex() == 3);

  auto frameThree = ring3.Acquire(128, 0);
  CHECK(frameThree.Offset() == 0);
  CHECK(frameThree.Offset() == offsets3[0]);
  CHECK(frameThree.Offset() + frameThree.Span().size() <= slotSize3);

  // Frames 1 and 2 remain untouched.
  CHECK(ReadByteAt(ring3.GetBuffer(), offsets3[1]) == 0x31);
  CHECK(ReadByteAt(ring3.GetBuffer(), offsets3[2]) == 0x32);

  std::fill(frameThree.Span().begin(), frameThree.Span().end(), std::byte{0x33});
  CHECK(ReadByteAt(ring3.GetBuffer(), offsets3[0]) == 0x33);

  device3->EndFrame();
  ring3.OnFrameCompleted(3);
}
