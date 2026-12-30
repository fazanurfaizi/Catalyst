// Compile-only boundary check: every public RHI header must compile without
// pulling backend headers (glad/GL/GLFW/Vulkan) into the include path.

#include "engine/graphics/BindGroup.hpp"
#include "engine/graphics/BindGroupLayout.hpp"
#include "engine/graphics/Buffer.hpp"
#include "engine/graphics/CommandList.hpp"
#include "engine/graphics/Device.hpp"
#include "engine/graphics/DeviceInfo.hpp"
#include "engine/graphics/EnumOps.hpp"
#include "engine/graphics/Enums.hpp"
#include "engine/graphics/Pipeline.hpp"
#include "engine/graphics/PipelineState.hpp"
#include "engine/graphics/RenderPass.hpp"
#include "engine/graphics/RingBuffer.hpp"
#include "engine/graphics/RingBufferRange.hpp"
#include "engine/graphics/Sampler.hpp"
#include "engine/graphics/Shader.hpp"
#include "engine/graphics/ShaderStages.hpp"
#include "engine/graphics/SwapChain.hpp"
#include "engine/graphics/Texture.hpp"

int main() { return 0; }
