#include "engine/graphics/BindGroupLayout.hpp"

#if defined(CATALYST_RHI_GL)
#include "engine/graphics/gl/gl_bind_group_layout.hpp"
#elif defined(CATALYST_RHI_VK)
// #include "engine/graphics/vk/vk_bind_group_layout.hpp"
#else
#error "No RHI backend selected"
#endif

#include "engine/graphics/Device.hpp"

namespace engine::graphics {

BindGroupLayout::BindGroupLayout(Device &device,
                                 const BindGroupLayoutCreateInfo &createInfo)
    : m_impl{std::make_unique<BindGroupLayoutImpl>(device, createInfo)} {}

BindGroupLayout::~BindGroupLayout() = default;

BindGroupLayoutImpl &BindGroupLayout::GetImpl() { return *m_impl; }

} // namespace engine::graphics
