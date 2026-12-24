#include "engine/graphics/RenderPass.hpp"

#if defined(CATALYST_RHI_GL)
#include "engine/graphics/gl/gl_render_pass.hpp"
#elif defined(CATALYST_RHI_VK)
#include "engine/rhi/vk/vk_render_pass.hpp"
#else
#error "No RHI backend selected"
#endif // defined (CATALYST_RHI_GL)

namespace engine::graphics {

RenderPass::RenderPass(Device &device, const RenderPassDescription &description)
    : m_impl{std::make_unique<RenderPassImpl>(device, description)} {}

RenderPass::~RenderPass() = default;

RenderPassImpl &RenderPass::GetImpl() { return *m_impl; }

const RenderPassImpl &RenderPass::GetImpl() const { return *m_impl; }

} // namespace engine::graphics
