add_executable(engine_tests
  test_main.cpp
  asset/test_atomic_file_writer.cpp
  asset/test_registry_serializer.cpp
  asset/test_asset_manager_editor.cpp
  asset/test_audio_engine.cpp
  asset/test_importers.cpp
  core/test_game_config_serializer.cpp
)

target_link_libraries(engine_tests PRIVATE
  engine
  nlohmann_json::nlohmann_json
)

target_include_directories(engine_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

target_compile_definitions(engine_tests PRIVATE
  CATALYST_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)

if(CATALYST_WARNING_FLAGS)
  target_compile_options(engine_tests PRIVATE ${CATALYST_WARNING_FLAGS})
endif()

if(CATALYST_RHI_BACKEND STREQUAL "opengl")
  target_sources(engine_tests PRIVATE
    rhi/test_gl_draw.cpp
    rhi/test_ringbuffer.cpp
  )

  target_compile_definitions(engine_tests PRIVATE CATALYST_RHI_GL=1)

  target_link_libraries(engine_tests PRIVATE
    glad
    glfw
  )
endif()

add_executable(golden_tests
  graphics/test_golden.cpp
)

target_include_directories(golden_tests PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}
)

target_compile_definitions(golden_tests PRIVATE
  CATALYST_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
  CATALYST_GAME_EXE="$<TARGET_FILE:${CATALYST_EXE_TARGET_NAME}>"
)

add_dependencies(golden_tests ${CATALYST_EXE_TARGET_NAME})

if(CATALYST_WARNING_FLAGS)
  target_compile_options(golden_tests PRIVATE ${CATALYST_WARNING_FLAGS})
endif()

add_test(NAME engine_tests COMMAND engine_tests)
add_test(NAME golden_tests COMMAND golden_tests)
