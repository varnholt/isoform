# The editor's icons, drawn from the Isoform scenes in resources/icons: build the target "icons" and
# find them in <build folder>/icons. It also renews resources/icons/sheets, the pictures the editor
# has built in. The icons are computed on the CPU, so no graphics card is needed.
add_executable(make_icons main.cpp)
# stb_image_write ships with GLFW
target_include_directories(make_icons PRIVATE ${glfw_SOURCE_DIR}/deps)
target_link_libraries(make_icons PRIVATE core cpusdf)

set(ICON_SCENES ${PROJECT_SOURCE_DIR}/resources/icons)
set(ICON_OUTPUT ${PROJECT_BINARY_DIR}/icons)
file(GLOB_RECURSE ICON_INPUTS CONFIGURE_DEPENDS ${ICON_SCENES}/*.isoform)
add_custom_command(
    OUTPUT ${ICON_OUTPUT}/icons.stamp
    COMMAND make_icons ${ICON_SCENES} ${ICON_OUTPUT}
    COMMAND ${CMAKE_COMMAND} -E touch ${ICON_OUTPUT}/icons.stamp
    DEPENDS make_icons ${ICON_INPUTS} ${ICON_SCENES}/styles.json
    COMMENT "Drawing the icons"
    VERBATIM)
add_custom_target(icons DEPENDS ${ICON_OUTPUT}/icons.stamp)

# The pictures on the tiles of the Create and Parts panels, in resources/tiles: one per shape that
# comes with Isoform, without colours. The target "tiles" draws those that are out of date. It needs
# a graphics card, so the results are kept in the repository; the core tests tell when one is old.
if(NOT EMSCRIPTEN)
    add_executable(make_tiles maketiles.cpp)
    target_include_directories(make_tiles PRIVATE ${glfw_SOURCE_DIR}/deps)
    target_link_libraries(make_tiles PRIVATE gpu fast_gpu)
    add_custom_target(
        tiles
        COMMAND make_tiles ${PROJECT_SOURCE_DIR}
        COMMENT "Drawing the tiles that are out of date"
        VERBATIM)
endif()
