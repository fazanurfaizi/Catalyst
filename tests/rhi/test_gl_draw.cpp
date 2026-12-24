#include "test_harness.hpp"

#include "engine/graphics/BindGroup.hpp"
#include "engine/graphics/BindGroupLayout.hpp"
#include "engine/graphics/Buffer.hpp"
#include "engine/graphics/Device.hpp"
#include "engine/graphics/Pipeline.hpp"
#include "engine/graphics/RenderPass.hpp"
#include "engine/graphics/ShaderStages.hpp"
#include "engine/graphics/Texture.hpp"
#include "engine/graphics/CommandList.hpp"
#include "engine/graphics/gl/gl_render_pass.hpp"
#include "engine/platform/Window.hpp"

#include <GLFW/glfw3.h>
#include <glad/gl.h>

#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>

using namespace engine::graphics;

namespace {

constexpr const char *kVertexSource = R"(#version 450 core
void main() {
  vec2 p;
  if (gl_VertexID == 0) {
    p = vec2(-1.0, -1.0);
  } else if (gl_VertexID == 1) {
    p = vec2(0.0, -1.0);
  } else {
    p = vec2(-1.0, 0.0);
  }
  gl_Position = vec4(p, 0.0, 1.0);
}
)";

constexpr const char *kFragmentSource = R"(#version 450 core
layout(std140, binding = 0) uniform DrawColor {
  vec4 color;
};
layout(location = 0) out vec4 oColor;
void main() {
  oColor = color;
}
)";

[[nodiscard]] bool WriteTextFile(const std::filesystem::path &path,
                                 const char *text) {
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  if (!out) {
    return false;
  }
  out << text;
  return static_cast<bool>(out);
}

} // namespace

void RunGlDrawTests() {
  engine::platform::WindowConfig windowConfig;
  windowConfig.title = "rhi-gl-draw-test";
  windowConfig.width = 64;
  windowConfig.height = 64;
  windowConfig.resizable = false;
  windowConfig.fullscreen = false;

  auto window = engine::platform::Window::Create(windowConfig);
  CHECK(window != nullptr);
  if (!window) {
    return;
  }

  if (gladLoadGL(glfwGetProcAddress) == 0) {
    CHECK(false);
    return;
  }

  DeviceCreateInfo deviceInfo;
  deviceInfo.nativeWindow = window->GlfwHandle();
  deviceInfo.framesInFlight = 2;
  deviceInfo.vsync = false;

  auto device = Device::Create(deviceInfo);
  CHECK(device != nullptr);
  if (!device) {
    return;
  }

  constexpr std::uint32_t kExtent = 64;

  TextureCreateInfo textureInfo;
  textureInfo.format = Format::RGBA8_Unorm;
  textureInfo.width = kExtent;
  textureInfo.height = kExtent;
  textureInfo.usage = TextureUsage::ColorAttachment;
  textureInfo.debugName = "rhi_test_target";
  auto target = device->CreateTexture(textureInfo);
  CHECK(target != nullptr);

  ColorAttachment color;
  color.texture = target.get();
  color.load = LoadAction::Clear;
  color.store = StoreAction::Store;
  color.clearValue = {0.0, 0.0, 1.0, 1.0};

  RenderPassDescription passDescription;
  passDescription.colors.push_back(color);
  passDescription.width = kExtent;
  passDescription.height = kExtent;
  passDescription.debugName = "rhi_test_pass";
  auto renderPass = device->CreateRenderPass(passDescription);
  CHECK(renderPass != nullptr);

  const std::filesystem::path tempDir = std::filesystem::temp_directory_path();
  const std::filesystem::path vertPath =
      tempDir / "catalyst_rhi_test_color.vert.glsl";
  const std::filesystem::path fragPath =
      tempDir / "catalyst_rhi_test_color.frag.glsl";
  const bool wroteShaders = WriteTextFile(vertPath, kVertexSource) &&
                            WriteTextFile(fragPath, kFragmentSource);
  CHECK(wroteShaders);
  if (!wroteShaders) {
    return;
  }

  ShaderStagesCreateInfo stagesInfo;
  stagesInfo.name = "rhi_test_color";

  ShaderStageSource vertStage;
  vertStage.stage = ShaderStage::Vertex;
  vertStage.path = vertPath.string();
  vertStage.entryPoint = "main";
  stagesInfo.stages.push_back(vertStage);

  ShaderStageSource fragStage;
  fragStage.stage = ShaderStage::Fragment;
  fragStage.path = fragPath.string();
  fragStage.entryPoint = "main";
  stagesInfo.stages.push_back(fragStage);

  auto shaderStages = device->CreateShaderStages(stagesInfo);
  CHECK(shaderStages != nullptr);

  const std::array<float, 4> green = {0.0f, 1.0f, 0.0f, 1.0f};
  BufferCreateInfo bufferInfo;
  bufferInfo.capacity = sizeof(green);
  bufferInfo.usage = BufferUsage::Uniform;
  bufferInfo.initData = green.data();
  bufferInfo.debugName = "rhi_test_color_ubo";
  auto ubo = device->CreateBuffer(bufferInfo);
  CHECK(ubo != nullptr);

  BindGroupLayoutCreateInfo layoutInfo;
  BindGroupLayoutBinding colorBinding;
  colorBinding.binding = 0;
  colorBinding.type = BindingType::UniformBuffer;
  colorBinding.stages = ShaderStageFlags::Fragment;
  layoutInfo.bindings.push_back(colorBinding);
  layoutInfo.debugName = "rhi_test_color_layout";
  auto layout = device->CreateBindGroupLayout(layoutInfo);
  CHECK(layout != nullptr);

  BindGroupCreateInfo groupInfo;
  groupInfo.layout = layout.get();
  BindGroupEntry colorEntry;
  colorEntry.binding = 0;
  colorEntry.buffer = ubo.get();
  colorEntry.offset = 0;
  colorEntry.size = sizeof(green);
  groupInfo.entries.push_back(colorEntry);
  groupInfo.debugName = "rhi_test_color_group";
  auto bindGroup = device->CreateBindGroup(groupInfo);
  CHECK(bindGroup != nullptr);

  PipelineCreateInfo pipelineInfo;
  pipelineInfo.name = "rhi_test_color_pipeline";
  pipelineInfo.shaderStages = shaderStages.get();
  pipelineInfo.colorBlend = ColorBlendState::Disabled();
  pipelineInfo.depthStencil = DepthStencilState::TestDisabled();
  pipelineInfo.inputAssembly.topology = PrimitiveTopology::TriangleList;
  pipelineInfo.colorAttachmentFormats.push_back(Format::RGBA8_Unorm);
  pipelineInfo.sampleCount = 1;
  auto pipeline = device->CreatePipeline(pipelineInfo);
  CHECK(pipeline != nullptr);

  CommandList &cmd = device->Cmd();
  cmd.BeginRenderPass(*renderPass);
  cmd.SetPipeline(*pipeline);
  cmd.SetBindGroup(0, *bindGroup);
  cmd.Draw(3, 0);
  cmd.EndRenderPass();

  glBindFramebuffer(GL_READ_FRAMEBUFFER, renderPass->GetImpl().Fbo());

  std::array<std::uint8_t, 4> inside = {};
  std::array<std::uint8_t, 4> outside = {};
  glReadPixels(8, 8, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, inside.data());
  glReadPixels(48, 48, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, outside.data());

  // Bottom-left triangle covered pixel (8, 8) with the UBO colour (green).
  CHECK(inside[0] == 0);
  CHECK(inside[1] == 255);
  CHECK(inside[2] == 0);
  CHECK(inside[3] == 255);

  // Outside the triangle the clear colour (blue) remains.
  CHECK(outside[0] == 0);
  CHECK(outside[1] == 0);
  CHECK(outside[2] == 255);
  CHECK(outside[3] == 255);

  std::error_code ec;
  std::filesystem::remove(vertPath, ec);
  std::filesystem::remove(fragPath, ec);
}

