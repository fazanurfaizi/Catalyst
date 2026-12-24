#include "engine/graphics/gl/gl_render_pass.hpp"

#include "engine/graphics/RenderPass.hpp"
#include "engine/graphics/gl/gl_objects.hpp"
#include "engine/graphics/gl/gl_texture.hpp"
#include "engine/utils/Logger.hpp"
#include "glad/gl.h"

#include <array>
#include <cassert>
#include <cstddef>
#include <cstdlib>

namespace engine::graphics {

namespace {

constexpr std::size_t kMaxColorAttachments = 8;

[[nodiscard]] GLuint GlNameOf(const Texture *texture) {
  return const_cast<Texture *>(texture)->GetImpl().GlHandle().GlName();
}

[[nodiscard]] GLenum ToGlColorAttachment(const std::size_t index) {
  return static_cast<GLenum>(static_cast<GLuint>(GL_COLOR_ATTACHMENT0) +
                             static_cast<GLuint>(index));
}

[[nodiscard]] const char *GlStatusName(const GLenum status) {
  switch (status) {
  case GL_FRAMEBUFFER_COMPLETE:
    return "GL_FRAMEBUFFER_COMPLETE";
  case GL_FRAMEBUFFER_UNDEFINED:
    return "GL_FRAMEBUFFER_UNDEFINED";
  case GL_FRAMEBUFFER_INCOMPLETE_ATTACHMENT:
    return "GL_FRAMEBUFFER_INCOMPLETE_ATTACHMENT";
  case GL_FRAMEBUFFER_INCOMPLETE_MISSING_ATTACHMENT:
    return "GL_FRAMEBUFFER_INCOMPLETE_MISSING_ATTACHMENT";
  case GL_FRAMEBUFFER_INCOMPLETE_DRAW_BUFFER:
    return "GL_FRAMEBUFFER_INCOMPLETE_DRAW_BUFFER";
  case GL_FRAMEBUFFER_INCOMPLETE_READ_BUFFER:
    return "GL_FRAMEBUFFER_INCOMPLETE_READ_BUFFER";
  case GL_FRAMEBUFFER_UNSUPPORTED:
    return "GL_FRAMEBUFFER_UNSUPPORTED";
  case GL_FRAMEBUFFER_INCOMPLETE_MULTISAMPLE:
    return "GL_FRAMEBUFFER_INCOMPLETE_MULTISAMPLE";
  case GL_FRAMEBUFFER_INCOMPLETE_LAYER_TARGETS:
    return "GL_FRAMEBUFFER_INCOMPLETE_LAYER_TARGETS";
  default:
    return "unknown";
  }
}

} // namespace

RenderPassImpl::RenderPassImpl(Device &device,
                               const RenderPassDescription &description)
    : m_device(device), m_description(description) {
  assert(!description.colors.empty() ||
         description.depth.load != LoadAction::DontCare);
  assert(description.colors.size() <= kMaxColorAttachments);

  if (IsDefaultFramebuffer(description)) {
    return;
  }

  if (description.width == 0 || description.height == 0) {
    Logger::Error("[gl/RenderPass] render pass '%s' has a zero extent (%dx%d)",
                  description.debugName != nullptr ? description.debugName
                                                   : "<unnamed>",
                  description.width, description.height);
    std::abort();
  }

  GLuint fbo = 0;
  glCreateFramebuffers(1, &fbo);
  m_fbo = GLFramebuffer(fbo);

  std::array<GLenum, kMaxColorAttachments> drawBuffers;
  for (std::size_t i = 0; i < description.colors.size(); ++i) {
    const ColorAttachment &attachment = description.colors[i];
    if (attachment.texture == nullptr) {
      Logger::Error("[gl/RenderPass] render pass '%s' mixes the swapchain image "
                    "with texture attachments",
                    description.debugName != nullptr ? description.debugName
                                                     : "<unnamed>");
      std::abort();
    }
    glNamedFramebufferTexture(fbo, ToGlColorAttachment(i),
                              GlNameOf(attachment.texture), 0);
    drawBuffers[i] = ToGlColorAttachment(i);
  }

  if (description.colors.empty()) {
    const GLenum none = GL_NONE;
    glNamedFramebufferDrawBuffers(fbo, 1, &none);
  } else {
    glNamedFramebufferDrawBuffers(
        fbo, static_cast<GLsizei>(description.colors.size()),
        drawBuffers.data());
  }

  if (description.depth.texture != nullptr) {
    glNamedFramebufferTexture(fbo, GL_DEPTH_STENCIL_ATTACHMENT,
                              GlNameOf(description.depth.texture), 0);
  } else if (description.depth.load != LoadAction::DontCare ||
             description.depth.store != StoreAction::DontCare) {
    GLuint renderbuffer = 0;
    glCreateRenderbuffers(1, &renderbuffer);
    m_depthRenderbuffer = GLRenderbuffer(renderbuffer);
    glNamedRenderbufferStorage(renderbuffer, GL_DEPTH24_STENCIL8,
                               static_cast<GLsizei>(description.width),
                               static_cast<GLsizei>(description.height));
    glNamedFramebufferRenderbuffer(fbo, GL_DEPTH_STENCIL_ATTACHMENT,
                                   GL_RENDERBUFFER, renderbuffer);
  }

  const GLenum status = glCheckNamedFramebufferStatus(fbo, GL_FRAMEBUFFER);
  if (status != GL_FRAMEBUFFER_COMPLETE) {
    Logger::Error("[gl/RenderPass] framebuffer for render pass '%s' is "
                  "incomplete: %s (0x%04x)",
                  description.debugName != nullptr ? description.debugName
                                                   : "<unnamed>",
                  GlStatusName(status), static_cast<unsigned>(status));
    std::abort();
  }
}

void RenderPassImpl::Begin(
    [[__maybe_unused__]] CommandList &commandList) const {
  const RenderPassDescription &description = m_description;

  glBindFramebuffer(GL_FRAMEBUFFER, m_fbo.GlName());
  glViewport(static_cast<GLint>(description.x),
             static_cast<GLint>(description.y),
             static_cast<GLsizei>(description.width),
             static_cast<GLsizei>(description.height));

  for (std::size_t i = 0; i < description.colors.size(); ++i) {
    const ColorAttachment &attachment = description.colors[i];
    if (attachment.load != LoadAction::Clear) {
      continue;
    }
    const std::array<GLfloat, 4> value = {
        static_cast<GLfloat>(attachment.clearValue[0]),
        static_cast<GLfloat>(attachment.clearValue[1]),
        static_cast<GLfloat>(attachment.clearValue[2]),
        static_cast<GLfloat>(attachment.clearValue[3]),
    };
    glClearBufferfv(GL_COLOR, static_cast<GLint>(i), value.data());
  }

  if (description.depth.load == LoadAction::Clear) {
    glClearBufferfi(GL_DEPTH_STENCIL, 0,
                    static_cast<GLfloat>(description.depth.clearDepth),
                    static_cast<GLint>(description.depth.clearStencil));
  }
}

void RenderPassImpl::End([[__maybe_unused__]] CommandList &commandList) const {
  if (m_fbo.GlName() == 0) {
    return;
  }

  std::array<GLenum, kMaxColorAttachments> discarded;
  GLsizei count = 0;
  for (std::size_t i = 0; i < m_description.colors.size(); ++i) {
    if (m_description.colors[i].store == StoreAction::DontCare) {
      discarded[static_cast<std::size_t>(count)] = ToGlColorAttachment(i);
      ++count;
    }
  }

  if (count > 0) {
    glInvalidateNamedFramebufferData(m_fbo.GlName(), count, discarded.data());
  }

  if (m_description.depth.store == StoreAction::DontCare &&
      HasDepthAttachment()) {
    const GLenum depth = GL_DEPTH_STENCIL_ATTACHMENT;
    glInvalidateNamedFramebufferData(m_fbo.GlName(), 1, &depth);
  }
}

bool RenderPassImpl::IsDefaultFramebuffer(
    const RenderPassDescription &description) {
  return description.colors.size() == 1 &&
         description.colors[0].texture == nullptr;
}

bool RenderPassImpl::HasDepthAttachment() const {
  return m_description.depth.texture != nullptr ||
         m_depthRenderbuffer.GlName() != 0;
}

} // namespace engine::graphics
