#pragma once

#include "engine/graphics/SwapChain.hpp"

#include <cstdint>
#include <vector>

struct GLFWwindow;

namespace engine::graphics {

class GLDevice;

// The GL swapchain is the window's default framebuffer. There is no texture
// object behind it, so CurrentTexture() returns nullptr; that is the documented
// encoding for "the swapchain image" (see SwapChain::CurrentTexture).
//
// Capture protocol: arm with RequestCapture() before the frame, then call
// ReadBackCapture() after Present(). The pixels are sampled from GL_BACK just
// before the buffer swap, so the returned image is the frame that was presented.
class GLSwapChain final : public SwapChain {
public:
  explicit GLSwapChain(GLDevice &device, void *nativeWindow);
  ~GLSwapChain() override = default;

  GLSwapChain(const GLSwapChain &) = delete;
  GLSwapChain &operator=(const GLSwapChain &) = delete;

  void Resize(std::uint32_t width, std::uint32_t height) override;

  void Present() override;

  [[nodiscard]] Texture *CurrentTexture() override;

  [[nodiscard]] std::uint32_t Width() const override { return m_width; }

  [[nodiscard]] std::uint32_t Height() const override { return m_height; }

  [[nodiscard]] Format ColorFormat() const override { return Format::RGBA8_Unorm; }

  void RequestCapture() override;

  bool ReadBackCapture(std::uint32_t &outWidth, std::uint32_t &outHeight,
                       std::vector<std::byte> &outRgba8) override;

  // Backend-internal: follow the window's framebuffer extent. Called once per
  // BeginFrame so that a resize does not have to be routed through the game loop.
  void SyncExtent();

private:
  void CaptureBackBuffer();

  GLDevice &m_device;
  GLFWwindow *m_window{nullptr};
  std::uint32_t m_width{0};
  std::uint32_t m_height{0};

  bool m_captureRequested{false};
  bool m_captureReady{false};
  std::uint32_t m_captureWidth{0};
  std::uint32_t m_captureHeight{0};
  std::vector<std::byte> m_capturePixels;
};

} // namespace engine::graphics
