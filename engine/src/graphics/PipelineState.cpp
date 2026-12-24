#include "engine/graphics/PipelineState.hpp"

namespace engine::graphics {

ColorBlendState ColorBlendState::AlphaBlend() {
  ColorBlendState state;
  state.enabled = true;
  state.rgb.equation = BlendEquation::Add;
  state.rgb.source = BlendFactor::SrcAlpha;
  state.rgb.destination = BlendFactor::OneMinusSrcAlpha;
  state.alpha.equation = BlendEquation::Add;
  state.alpha.source = BlendFactor::One;
  state.alpha.destination = BlendFactor::OneMinusSrcAlpha;
  return state;
}

ColorBlendState ColorBlendState::Disabled() { return ColorBlendState{}; }

DepthStencilState DepthStencilState::TestDisabled() {
  return DepthStencilState{};
}

DepthStencilState DepthStencilState::TestEnabled() {
  DepthStencilState state;
  state.depthTest = true;
  state.depthWrite = true;
  state.depthCompare = CompareOp::Less;
  return state;
}

} // namespace engine::graphics
