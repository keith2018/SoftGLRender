set(RENDER_TEST_TARGET SoftGLRenderTest)

add_executable(${RENDER_TEST_TARGET}
        ${CMAKE_CURRENT_SOURCE_DIR}/test_render_cli.cpp
        )

target_compile_options(${RENDER_TEST_TARGET} PRIVATE ${SOFTGL_COMPILE_OPTS})
target_compile_definitions(${RENDER_TEST_TARGET} PRIVATE
        SOFTGL_ROOT_DIR="${CMAKE_SOURCE_DIR}"
        )
target_link_libraries(${RENDER_TEST_TARGET} PRIVATE ${CORE_LIB_NAME})

# Copy runtime assets/shaders/cache alongside the test executable as well
add_custom_command(TARGET ${RENDER_TEST_TARGET} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory
        ${CMAKE_SOURCE_DIR}/assets $<TARGET_FILE_DIR:${RENDER_TEST_TARGET}>/assets

        COMMAND ${CMAKE_COMMAND} -E copy_directory
        ${CMAKE_SOURCE_DIR}/src/Viewer/Shader/GLSL $<TARGET_FILE_DIR:${RENDER_TEST_TARGET}>/shaders/GLSL

        COMMAND ${CMAKE_COMMAND} -E copy_directory
        ${CMAKE_SOURCE_DIR}/cache $<TARGET_FILE_DIR:${RENDER_TEST_TARGET}>/cache
        )

set(TEST_OUTPUT_DIR "${CMAKE_BINARY_DIR}/test_outputs")

add_test(
        NAME render_cli_help
        COMMAND $<TARGET_FILE:${RENDER_TEST_TARGET}> --help
)

add_test(
        NAME render_cli_list_models
        COMMAND $<TARGET_FILE:${RENDER_TEST_TARGET}> --list-models --list-skyboxes
)

add_test(
        NAME render_functional_suite_software
        COMMAND $<TARGET_FILE:${RENDER_TEST_TARGET}>
        --run-suite
        --renderer software
        --width 256
        --height 256
        --output-dir "${TEST_OUTPUT_DIR}/suite_software"
)
