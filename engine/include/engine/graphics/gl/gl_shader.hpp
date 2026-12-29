#pragma once

#include "engine/graphics/ShaderStages.hpp"

#include <cstdint>

namespace engine::graphics {

[[nodiscard]] std::uint32_t
CompileGlProgram(const ShaderStagesCreateInfo &createInfo);

} // namespace engine::graphics
