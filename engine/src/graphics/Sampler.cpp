#include "engine/graphics/Sampler.hpp"

#if defined(CATALYST_RHI_GL)
#include "engine/graphics/gl/gl_sampler.hpp"
#elif defined(CATALYST_RHI_VK)
#include "engine/rhi/vk/vk_texture.hpp"
#else
#error "No RHI backend selected"
#endif // defined (CATALYST_RHI_GL)

#include "engine/graphics/Device.hpp"

namespace engine::graphics {

Sampler::Sampler(Device &device, const SamplerCreateInfo &createInfo)
    : m_impl{std::make_unique<SamplerImpl>(device, createInfo)} {}

Sampler::~Sampler() = default;

SamplerImpl &Sampler::GetImpl() { return *m_impl; }

} // namespace engine::rhi
