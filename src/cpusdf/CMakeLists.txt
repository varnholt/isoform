# The distance nodes of the library compiled as C++ (tools/glsl_to_cpp.py), for exact distances on
# the CPU. The generator runs at configure time and again whenever a library file or the generator
# changes.
find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(CPUSDF_GENERATED ${PROJECT_BINARY_DIR}/cpusdf)
set(CPUSDF_EXCLUDED ${CMAKE_CURRENT_SOURCE_DIR}/excluded_nodes.txt)
file(
    GLOB
    CPUSDF_INPUTS
    CONFIGURE_DEPENDS
    ${PROJECT_SOURCE_DIR}/library/primitives/*.glsl
    ${PROJECT_SOURCE_DIR}/library/modifiers/*.glsl
    ${PROJECT_SOURCE_DIR}/library/operations/*.glsl
    ${PROJECT_SOURCE_DIR}/library/profiles/*.glsl
    ${PROJECT_SOURCE_DIR}/library/patterns/*.glsl)
list(
    APPEND
    CPUSDF_INPUTS
    ${PROJECT_SOURCE_DIR}/shaders/sdf.glsl
    ${PROJECT_SOURCE_DIR}/shaders/machineparts.glsl
    ${PROJECT_SOURCE_DIR}/shaders/fasteners.glsl
    ${PROJECT_SOURCE_DIR}/shaders/surface.glsl
    ${PROJECT_SOURCE_DIR}/shaders/pointlistpieces.glsl
    ${PROJECT_SOURCE_DIR}/shaders/textdistance.glsl
    ${PROJECT_SOURCE_DIR}/shaders/balllist.glsl
    ${PROJECT_SOURCE_DIR}/shaders/balllist_surface.glsl
    ${PROJECT_SOURCE_DIR}/src/core/metricsizes.cpp
    ${PROJECT_SOURCE_DIR}/tools/glsl_to_cpp.py
    ${CPUSDF_EXCLUDED})
set_property(
    DIRECTORY
    APPEND
    PROPERTY CMAKE_CONFIGURE_DEPENDS ${CPUSDF_INPUTS})
execute_process(
    COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tools/glsl_to_cpp.py ${PROJECT_SOURCE_DIR}
            ${CPUSDF_GENERATED} --exclude ${CPUSDF_EXCLUDED} COMMAND_ERROR_IS_FATAL ANY)
file(STRINGS ${CPUSDF_GENERATED}/sources.txt CPUSDF_NODE_FILES)
list(TRANSFORM CPUSDF_NODE_FILES PREPEND ${CPUSDF_GENERATED}/)

add_library(cpusdf STATIC ${CPUSDF_NODE_FILES} ${CPUSDF_GENERATED}/registry.cpp cpunode.h
                          glslcompat.h cpuscene.cpp cpuscene.h)
target_include_directories(cpusdf PRIVATE ${CPUSDF_GENERATED})
target_link_libraries(cpusdf PUBLIC core)
if(MSVC)
    target_compile_options(cpusdf PRIVATE /W0)
endif()
