# GoogleTest 1.12.1 is the last release that supports C++11.
# Tests inherit the project C++ standard (C++11 or newer).

# GoogleTest submodule
set(BUILD_GMOCK OFF CACHE BOOL "" FORCE)
set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
add_subdirectory(googletest)

include(GoogleTest)

# Shared asset copy target (avoids parallel POST_BUILD file-lock races on Windows)
add_custom_target(SoftGLTestAssets
        COMMAND ${CMAKE_COMMAND} -E copy_directory
        ${CMAKE_SOURCE_DIR}/assets ${EXECUTABLE_OUTPUT_PATH}/assets
        COMMAND ${CMAKE_COMMAND} -E copy_directory
        ${CMAKE_SOURCE_DIR}/src/Viewer/Shader/GLSL ${EXECUTABLE_OUTPUT_PATH}/shaders/GLSL
        COMMAND ${CMAKE_COMMAND} -E copy_directory
        ${CMAKE_SOURCE_DIR}/cache ${EXECUTABLE_OUTPUT_PATH}/cache
        )

# ---------------------------------------------------------------------------
# 1. GoogleTest Unit & Functional Regression Suite
# ---------------------------------------------------------------------------
set(UNIT_TEST_TARGET SoftGLUnitTests)

add_executable(${UNIT_TEST_TARGET}
        ${CMAKE_CURRENT_SOURCE_DIR}/test_base.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/test_viewer_core.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/test_software_pipeline.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/test_rhi_backends.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/test_render_functional.cpp
        )

target_compile_options(${UNIT_TEST_TARGET} PRIVATE ${SOFTGL_COMPILE_OPTS})
target_compile_definitions(${UNIT_TEST_TARGET} PRIVATE
        SOFTGL_ROOT_DIR="${CMAKE_SOURCE_DIR}"
        )
target_include_directories(${UNIT_TEST_TARGET} PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}
        )
target_link_libraries(${UNIT_TEST_TARGET} PRIVATE
        ${CORE_LIB_NAME}
        GTest::gtest_main
        )
add_dependencies(${UNIT_TEST_TARGET} SoftGLTestAssets)

gtest_discover_tests(${UNIT_TEST_TARGET}
        WORKING_DIRECTORY $<TARGET_FILE_DIR:${UNIT_TEST_TARGET}>
        DISCOVERY_MODE PRE_TEST
        )

# ---------------------------------------------------------------------------
# 2. CLI Offscreen Renderer Tool (for ad-hoc rendering & golden image diff)
# ---------------------------------------------------------------------------
set(RENDER_TEST_TARGET SoftGLRenderTest)

add_executable(${RENDER_TEST_TARGET}
        ${CMAKE_CURRENT_SOURCE_DIR}/test_render_cli.cpp
        )

target_compile_options(${RENDER_TEST_TARGET} PRIVATE ${SOFTGL_COMPILE_OPTS})
target_compile_definitions(${RENDER_TEST_TARGET} PRIVATE
        SOFTGL_ROOT_DIR="${CMAKE_SOURCE_DIR}"
        )
target_link_libraries(${RENDER_TEST_TARGET} PRIVATE ${CORE_LIB_NAME})
add_dependencies(${RENDER_TEST_TARGET} SoftGLTestAssets)

add_test(
        NAME render_cli_help
        COMMAND $<TARGET_FILE:${RENDER_TEST_TARGET}> --help
)

add_test(
        NAME render_cli_list_models
        COMMAND $<TARGET_FILE:${RENDER_TEST_TARGET}> --list-models --list-skyboxes
)
