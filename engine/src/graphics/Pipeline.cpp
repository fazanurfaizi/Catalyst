#include "engine/graphics/Pipeline.hpp"

#if defined(CATALYST_RHI_GL)
#include "engine/graphics/gl/gl_pipeline.hpp"
#elif defined(CATALYST_RHI_VK)
// #include "engine/graphics/vk/vk_pipeline.hpp"
#else
#error "No RHI backend selected"
#endif

#include "engine/graphics/Device.hpp"

namespace engine::graphics {

Pipeline::Pipeline(Device &device, const PipelineCreateInfo &createInfo)
    : m_impl{std::make_unique<PipelineImpl>(device, createInfo)} {}

Pipeline::~Pipeline() = default;

const std::string &Pipeline::Name() const { return m_impl->CreateInfo().name; }

PipelineImpl &Pipeline::GetImpl() { return *m_impl; }

} // namespace engine::graphics
