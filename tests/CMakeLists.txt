# Every tests/*.cpp file is part of the test program; tests/check.h holds the tiny check macros.
file(GLOB TEST_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/*.cpp)
add_executable(core_tests ${TEST_SOURCES} check.h)
target_link_libraries(core_tests PRIVATE core)
add_test(NAME core_tests COMMAND core_tests)
