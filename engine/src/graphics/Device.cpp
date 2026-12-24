#include "engine/graphics/Device.hpp"

#if defined(CATALYST_RHI_GL)
#include "engine/graphics/gl/gl_device.hpp"
#elif defined(CATALYST_RHI_VK)
#error "Vulkan RHI backend is not implemented yet"
#else
#error "No RHI backend selected"
#endif

namespace engine::graphics {

std::unique_ptr<Device> Device::Create(const DeviceCreateInfo &createInfo) {
#if defined(CATALYST_RHI_GL)
  return std::make_unique<GLDevice>(createInfo);
#endif // defined(CATALYST_RHI_GL)
}

} // namespace engine::graphics
