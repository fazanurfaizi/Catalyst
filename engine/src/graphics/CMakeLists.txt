add_library(engine_graphics STATIC)

target_sources(engine_graphics PRIVATE
  Device.cpp
  Buffer.cpp
  Sampler.cpp
  Texture.cpp
  RenderPass.cpp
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
