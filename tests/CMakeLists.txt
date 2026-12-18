# Every tests/*.cpp file is part of the test program; tests/check.h holds the tiny check macros.
file(GLOB TEST_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/*.cpp)
add_executable(core_tests ${TEST_SOURCES} check.h)
target_link_libraries(core_tests PRIVATE core)
add_test(NAME core_tests COMMAND core_tests)

# Renders a small scene with the command line tool; fails when the view shows nothing. Needs an
# OpenGL 4.5 driver, like gpu_check, so CI runs only core_tests.
add_test(NAME cli_render
         COMMAND isoform_cli render ${PROJECT_SOURCE_DIR}/examples/sample_scene.isoform --out
                 ${CMAKE_CURRENT_BINARY_DIR}/cli_render --views front --size 64)
