#include "engine/graphics/ShaderStages.hpp"

#if defined(CATALYST_RHI_GL)
#include "engine/graphics/gl/gl_shader_stages.hpp"
#elif defined(CATALYST_RHI_VK)
#error "Vulkan RHI backend is not implemented yet"
#else
#error "No RHI backend selected"
#endif

#include "engine/graphics/Device.hpp"

namespace engine::graphics {

ShaderStages::ShaderStages(Device &device,
                           const ShaderStagesCreateInfo &createInfo)
    : m_impl{std::make_unique<ShaderStagesImpl>(device, createInfo)} {}

ShaderStages::~ShaderStages() = default;

const std::string &ShaderStages::Name() const { return m_impl->Name(); }

ShaderStagesImpl &ShaderStages::GetImpl() { return *m_impl; }

} // namespace engine::graphics
