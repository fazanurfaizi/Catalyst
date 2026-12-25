#pragma once

#include "engine/math/Color.hpp"
#include <cstdint>
#include <memory>
#include <vector>

namespace engine::graphics {

class Device;
class RenderPassImpl;
class Texture;

enum class LoadAction : std::uint8_t { DontCare, Clear, Load };
enum class StoreAction : std::uint8_t { DontCare, Store };

struct ColorAttachment {
  const Texture *texture{nullptr};
  LoadAction load{LoadAction::Clear};
  StoreAction store{StoreAction::Store};
  math::Color clearValue{math::kColorTransparent};
};

struct DepthAttachment {
  const Texture *texture{nullptr};
  LoadAction load{LoadAction::DontCare};
  StoreAction store{StoreAction::DontCare};
  double clearDepth{1.0};
  std::uint8_t clearStencil{0};
};

struct RenderPassDescription {
  std::vector<ColorAttachment> colors;
  DepthAttachment depth;
  std::uint32_t x{0}, y{0};
  std::uint32_t width{0}, height{0};
  const char *debugName{nullptr};
};

class RenderPass {
public:
  RenderPass(Device &device, const RenderPassDescription &description);
  ~RenderPass();

  RenderPass(const RenderPass &) = delete;
  RenderPass &operator=(const RenderPass &) = delete;

  [[nodiscard]] const RenderPassDescription &Description() const;
  [[nodiscard]] RenderPassImpl &GetImpl();
  [[nodiscard]] const RenderPassImpl &GetImpl() const;

private:
  std::unique_ptr<RenderPassImpl> m_impl;
};

} // namespace engine::graphics
