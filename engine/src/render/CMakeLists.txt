add_library(engine_render STATIC)

target_sources(engine_render PRIVATE
  Renderer.cpp

  pipeline/FullscreenQuad.cpp
  pipeline/RenderTarget.cpp

  gl/Shader.cpp

  sprite/SpriteBatch.cpp
  sprite/SpriteDrawList.cpp

  text/TextLayout.cpp
  text/TextRenderer.cpp
  text/Font.cpp

  texture/Texture.cpp

  lighting/LightRenderer.cpp
  lighting/LightTileCuller.cpp
)

target_include_directories(engine_render PUBLIC ${CMAKE_SOURCE_DIR}/engine/include)

target_link_libraries(engine_render
  PUBLIC
    engine_assets
    engine_resources
    engine_components
    engine_scene
    engine_math
    engine_utils
    engine_core
  PRIVATE
    glm
    glad
    glfw
)
