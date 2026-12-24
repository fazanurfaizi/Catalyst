#include "engine/graphics/gl/gl_swapchain.hpp"

#include "engine/graphics/gl/gl_device.hpp"
#include "engine/utils/Logger.hpp"

#include "glad/gl.h"

#include <GLFW/glfw3.h>

#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <utility>
#include <vector>

namespace engine::graphics {

GLSwapChain::GLSwapChain(GLDevice &device, void *nativeWindow)
    : m_device(device), m_window(static_cast<GLFWwindow *>(nativeWindow)) {
  if (m_window == nullptr) {
    Logger::Error("[gl/SwapChain] swapchain created with a null native window");
    std::abort();
  }
  SyncExtent();
}

void GLSwapChain::Resize(std::uint32_t width, std::uint32_t height) {
  if (width == 0 || height == 0) {
    return;
  }

  m_width = width;
  m_height = height;
}

void GLSwapChain::Present() {
  if (m_captureRequested) {
    CaptureBackBuffer();
  }
  glfwSwapBuffers(m_window);
}

Texture *GLSwapChain::CurrentTexture() { return nullptr; }

void GLSwapChain::RequestCapture() {
  m_captureRequested = true;
  m_captureReady = false;
}

bool GLSwapChain::ReadBackCapture(std::uint32_t &outWidth,
                                  std::uint32_t &outHeight,
                                  std::vector<std::byte> &outRgba8) {
  if (!m_captureReady) {
    return false;
  }

  outWidth = m_captureWidth;
  outHeight = m_captureHeight;
  outRgba8 = std::move(m_capturePixels);
  m_capturePixels.clear();
  m_captureReady = false;
  return true;
}

void GLSwapChain::SyncExtent() {
  int width = 0;
  int height = 0;
  glfwGetFramebufferSize(m_window, &width, &height);
  m_width = width > 0 ? static_cast<std::uint32_t>(width) : 0u;
  m_height = height > 0 ? static_cast<std::uint32_t>(height) : 0u;
}

void GLSwapChain::CaptureBackBuffer() {
  m_captureRequested = false;
  m_captureReady = false;

  if (m_width == 0 || m_height == 0) {
    return;
  }

  m_captureWidth = m_width;
  m_captureHeight = m_height;

  const std::size_t rowBytes = static_cast<std::size_t>(m_width) * 4u;
  const std::size_t byteCount = rowBytes * static_cast<std::size_t>(m_height);

  std::vector<std::byte> raw(byteCount);

  GLint previousAlignment = 4;
  glGetIntegerv(GL_PACK_ALIGNMENT, &previousAlignment);
  glPixelStorei(GL_PACK_ALIGNMENT, 1);
  glReadBuffer(GL_BACK);
  glReadPixels(0, 0, static_cast<GLsizei>(m_width),
               static_cast<GLsizei>(m_height), GL_RGBA, GL_UNSIGNED_BYTE,
               raw.data());
  glPixelStorei(GL_PACK_ALIGNMENT, previousAlignment);

  m_capturePixels.resize(byteCount);
  for (std::uint32_t y = 0; y < m_height; ++y) {
    const std::size_t sourceRow =
        static_cast<std::size_t>(m_height - 1u - y) * rowBytes;
    const std::size_t targetRow = static_cast<std::size_t>(y) * rowBytes;
    std::memcpy(m_capturePixels.data() + targetRow, raw.data() + sourceRow,
                rowBytes);
  }

  m_captureReady = true;
}

} // namespace engine::graphics
