# The editor's icons, drawn from the Isoform scenes in resources/icons: build the target "icons" and
# find them in <build folder>/icons. It also renews resources/icons/sheets, the pictures the editor
# has built in, for which it needs Python with Pillow. The icons are computed on the CPU, so no
# graphics card is needed.
add_executable(make_icons main.cpp)
# stb_image_write ships with GLFW
target_include_directories(make_icons PRIVATE ${glfw_SOURCE_DIR}/deps)
target_link_libraries(make_icons PRIVATE core cpusdf)

find_package(
    Python3
    COMPONENTS Interpreter
    QUIET)

set(ICON_SCENES ${PROJECT_SOURCE_DIR}/resources/icons)
set(ICON_OUTPUT ${PROJECT_BINARY_DIR}/icons)
file(GLOB_RECURSE ICON_INPUTS CONFIGURE_DEPENDS ${ICON_SCENES}/*.isoform)
add_custom_command(
    OUTPUT ${ICON_OUTPUT}/icons.stamp
    COMMAND make_icons ${ICON_SCENES} ${ICON_OUTPUT}
    COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tools/pack_icons.py ${ICON_OUTPUT}
            ${ICON_SCENES}/sheets
    COMMAND ${CMAKE_COMMAND} -E touch ${ICON_OUTPUT}/icons.stamp
    DEPENDS make_icons ${ICON_INPUTS} ${ICON_SCENES}/styles.json
            ${PROJECT_SOURCE_DIR}/tools/pack_icons.py
    COMMENT "Drawing the icons"
    VERBATIM)
add_custom_target(icons DEPENDS ${ICON_OUTPUT}/icons.stamp)
