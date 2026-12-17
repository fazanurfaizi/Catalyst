#include "engine/graphics/gl/gl_device.hpp"

#include "engine/graphics/Buffer.hpp"
#include "engine/graphics/gl/gl_command_list.hpp"
#include "engine/graphics/gl/gl_swapchain.hpp"
#include "engine/utils/Logger.hpp"

#include <algorithm>

namespace engine::graphics {

GLDevice::GLDevice(const DeviceCreateInfo &createInfo)
    : m_nativeWindow(createInfo.nativeWindow),
      m_framesInFlight(
          std::clamp(createInfo.framesInFlight, 1u, kMaxFramesInFlight)) {
  if (glGetString(GL_VERSION) == nullptr) {
    Logger::Error("[RHI/gl] no current OpenGL context; create and make the "
                  "window current first");
    std::abort();
  }

  QueryInfo();

  Logger::Info("[RHI/gl] %s | uniformBUfferAlignment=%u maxColorAttachments=%u "
               "framesInFlight=%u",
               m_backendName.c_str(), m_info.uniformBufferAlignment,
               m_info.maxColorAttachments, m_framesInFlight);

  m_swapChain = std::make_unique<GLSwapChain>(*this, m_nativeWindow);
  m_commandList = std::make_unique<GLCommandList>(*this);
}

} // namespace engine::graphics
