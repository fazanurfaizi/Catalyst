#include "engine/resources/ShaderAsset.hpp"

#include "engine/graphics/Device.hpp"
#include "engine/graphics/ShaderStages.hpp"
#include "engine/utils/Logger.hpp"

namespace engine::resources {

bool ShaderAsset::EnsureGpu() const {
  if (m_stages)
    return true;

  if (!cpu) {
    Logger::Error("[ShaderAsset] EnsureGpu: no CPU data");
    return false;
  }

  graphics::ShaderStagesCreateInfo info;
  info.name = cpu->debugName;
  info.stages = {
      {graphics::ShaderStage::Vertex, "", cpu->vertexSource, "main"},
      {graphics::ShaderStage::Fragment, "", cpu->fragmentSource, "main"},
  };

  m_stages = m_device.CreateShaderStages(info);
  return m_stages != nullptr;
}

void ShaderAsset::ReleaseGpu() const { m_stages.reset(); }

} // namespace engine::resources
