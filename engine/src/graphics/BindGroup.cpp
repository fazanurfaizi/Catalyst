#include "engine/graphics/BindGroup.hpp"

#if defined(CATALYST_RHI_GL)
#include "engine/graphics/gl/gl_bind_group.hpp"
#elif defined(CATALYST_RHI_VK)
// #include "engine/graphics/vk/vk_bind_group.hpp"
#else
#error "No RHI backend selected"
#endif

#include "engine/graphics/Device.hpp"

namespace engine::graphics {

BindGroup::BindGroup(Device &device, const BindGroupCreateInfo &createInfo)
    : m_impl{std::make_unique<BindGroupImpl>(device, createInfo)} {}

BindGroup::~BindGroup() = default;

BindGroupImpl &BindGroup::GetImpl() { return *m_impl; }

} // namespace engine::graphics
