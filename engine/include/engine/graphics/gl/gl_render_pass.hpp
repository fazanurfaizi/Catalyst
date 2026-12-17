#pragma once

#include "engine/graphics/RenderPass.hpp"
#include "engine/graphics/gl/gl_objects.hpp"

#include "glad/gl.h"

namespace engine::graphics {

class CommandList;

class RenderPassImpl final {
public:
  RenderPassImpl(Device &device, const RenderPassDescription &description);
  ~RenderPassImpl() = default;

  void Begin(CommandList &commandList) const;

  void End(CommandList &commandList) const;

  [[nodiscard]] const RenderPassDescription &Description() const {
    return m_description;
  }

  [[nodiscard]] GLuint Fbo() const noexcept { return m_fbo.GlName(); }

private:
  [[nodiscard]] static bool
  IsDefaultFramebuffer(const RenderPassDescription &description);

  [[nodiscard]] bool HasDepthAttachment() const;

  Device &m_device;
  RenderPassDescription m_description;
  GLFramebuffer m_fbo;
  GLRenderbuffer m_depthRenderbuffer;
};

} // namespace engine::graphics
