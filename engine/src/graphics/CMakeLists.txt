add_library(engine_graphics STATIC)

target_sources(engine_graphics PRIVATE
  BindGroup.cpp
  BindGroupLayout.cpp
  Buffer.cpp
  Device.cpp
  Enums.cpp
  Pipeline.cpp
  PipelineState.cpp
  RenderPass.cpp
  RingBuffer.cpp
  RingBufferRange.cpp
  Sampler.cpp
  ShaderStages.cpp
  Texture.cpp
)

target_include_directories(engine_graphics PUBLIC ${CMAKE_SOURCE_DIR}/engine/include)

if(CATALYST_RHI_BACKEND STREQUAL "opengl")
  target_sources(engine_graphics PRIVATE
    gl/gl_command_list.cpp
    gl/gl_device.cpp
    gl/gl_render_pass.cpp
    gl/gl_swapchain.cpp
    gl/gl_buffer.cpp
    gl/gl_sampler.cpp
    gl/gl_texture.cpp
    gl/gl_shader.cpp
    gl/gl_shader_stages.cpp
    gl/gl_pipeline.cpp
    gl/gl_bind_group_layout.cpp
    gl/gl_bind_group.cpp
  )

  target_compile_definitions(engine_graphics PRIVATE CATALYST_RHI_GL=1)
  target_link_libraries(engine_graphics
    PUBLIC
      engine_core
      engine_math
    PRIVATE
      glad
      glfw
      engine_utils
  )
elseif(CATALYST_RHI_BACKEND STREQUAL "vulkan")
  message(FATAL_ERROR
    "Vulkan RHI backend is not implemented yet; "
    "configure with -DCATALYST_RHI_BACKEND=opengl")
else()
  message(FATAL_ERROR "Unknown CATALYST_RHI_BACKEND: ${CATALYST_RHI_BACKEND}")
endif()
