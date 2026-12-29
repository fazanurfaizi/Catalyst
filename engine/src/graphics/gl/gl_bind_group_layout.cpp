#include "engine/graphics/gl/gl_bind_group_layout.hpp"

namespace engine::graphics {

BindGroupLayoutImpl::BindGroupLayoutImpl(
    Device &, const BindGroupLayoutCreateInfo &createInfo)
    : m_createInfo(createInfo) {}

} // namespace engine::graphics
