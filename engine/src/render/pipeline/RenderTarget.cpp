#include "engine/render/pipeline/RenderTarget.hpp"

#include "engine/graphics/Device.hpp"
#include "engine/math/Color.hpp"
#include "engine/utils/Logger.hpp"

#include <glad/gl.h>

namespace engine::render {

RenderTarget::~RenderTarget() { Release(); }

void RenderTarget::Create(graphics::Device &device, int width, int height) {
  if (width <= 0 || height <= 0) {
    Logger::Error("[render/RenderTarget] invalid size %dx%d", width, height);
    return;
  }

  if (m_device == &device && m_color && m_width == width &&
      m_height == height) {
    return;
  }

  m_device = &device;
  m_width = width;
  m_height = height;
  Rebuild();
}

void RenderTarget::Resize(graphics::Device &device, int width, int height) {
  Create(device, width, height);
}

void RenderTarget::Release() {
  m_pass.reset();
  m_depth.reset();
  m_color.reset();
}

void RenderTarget::Rebuild() {
  Release();

  graphics::TextureCreateInfo colorInfo;
  colorInfo.format = graphics::Format::RGBA16_Float;
  colorInfo.width = static_cast<std::uint32_t>(m_width);
  colorInfo.height = static_cast<std::uint32_t>(m_height);
  colorInfo.usage =
      graphics::TextureUsage::ColorAttachment | graphics::TextureUsage::Sampled;
  colorInfo.debugName = "RenderTarget.Color";
  m_color = m_device->CreateTexture(colorInfo);

  graphics::TextureCreateInfo depthInfo;
  depthInfo.format = graphics::Format::D24_Unorm_S8_Uint;
  depthInfo.width = static_cast<std::uint32_t>(m_width);
  depthInfo.height = static_cast<std::uint32_t>(m_height);
  depthInfo.usage =
      graphics::TextureUsage::DepthAttachment | graphics::TextureUsage::Sampled;
  depthInfo.debugName = "RenderTarget.Depth";
  m_depth = m_device->CreateTexture(depthInfo);

  graphics::RenderPassDescription passInfo;
  passInfo.width = static_cast<std::uint32_t>(m_width);
  passInfo.height = static_cast<std::uint32_t>(m_height);
  passInfo.debugName = "RenderTarget.Pass";

  graphics::ColorAttachment color;
  color.texture = m_color.get();
  color.load = graphics::LoadAction::Clear;
  color.store = graphics::StoreAction::Store;
  color.clearValue = math::kColorTransparent;
  passInfo.colors.push_back(color);

  passInfo.depth.texture = m_depth.get();
  passInfo.depth.load = graphics::LoadAction::Clear;
  passInfo.depth.store = graphics::StoreAction::Store;
  passInfo.depth.clearDepth = 1.0;

  m_pass = m_device->CreateRenderPass(passInfo);
}

} // namespace engine::render
