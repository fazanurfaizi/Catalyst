#pragma once

#include "engine/graphics/RenderPass.hpp"
#include "engine/graphics/Texture.hpp"
#include <memory>

namespace engine::graphics {
class Device;
} // namespace engine::graphics

namespace engine::render {

class RenderTarget {
public:
  RenderTarget() = default;
  ~RenderTarget();

  RenderTarget(const RenderTarget &) = delete;
  RenderTarget &operator=(const RenderTarget &) = delete;

  void Create(graphics::Device &device, int width, int height);
  void Resize(graphics::Device &device, int width, int height);

  graphics::RenderPass &Pass() const { return *m_pass; }
  graphics::Texture *Color() const { return m_color.get(); }
  graphics::Texture *Depth() const { return m_depth.get(); }

  int Width() const { return m_width; }
  int Height() const { return m_height; }

private:
  void Release();
  void Rebuild();

  graphics::Device *m_device = nullptr;
  std::unique_ptr<graphics::Texture> m_color;
  std::unique_ptr<graphics::Texture> m_depth;
  std::unique_ptr<graphics::RenderPass> m_pass;
  int m_width = 0;
  int m_height = 0;
};

} // namespace engine::render
