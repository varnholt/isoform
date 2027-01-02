# Every tests/*.cpp file is part of the test program; tests/check.h holds the tiny check macros.
# tests/contourfield.h samples a field the way the editor does, for several tests.
file(GLOB TEST_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/*.cpp)
# the asset module (UV unwrap, glTF writer) is tested when its folder is part of the tree
if(NOT TARGET asset)
    list(FILTER TEST_SOURCES EXCLUDE REGEX "test_uvunwrap|test_assetwriter|test_autounwrap")
endif()
add_executable(core_tests ${TEST_SOURCES} check.h contourfield.h shadertesthelpers.h)
target_link_libraries(core_tests PRIVATE core cpusdf)
target_compile_definitions(core_tests PRIVATE EXAMPLES_FOLDER="${PROJECT_SOURCE_DIR}/examples"
                                              SOURCE_FOLDER="${PROJECT_SOURCE_DIR}")
if(TARGET asset)
    target_link_libraries(core_tests PRIVATE asset)
endif()
add_test(NAME core_tests COMMAND core_tests)

# The tests below run the command line tool, which a WebAssembly build does not have.
if(NOT TARGET isoform_cli)
    return()
endif()

# Renders a small scene with the command line tool; fails when the view shows nothing. Needs an
# OpenGL 4.5 driver, provided by Mesa llvmpipe in Linux CI.
add_test(NAME cli_render
         COMMAND isoform_cli render ${PROJECT_SOURCE_DIR}/examples/sample_scene.isoform --out
                 ${CMAKE_CURRENT_BINARY_DIR}/cli_render --views front --size 64)

# Draws a short turntable; fails when a frame shows nothing, as when the shared camera misses the
# model.
add_test(NAME cli_turntable
         COMMAND isoform_cli render ${PROJECT_SOURCE_DIR}/examples/sample_scene.isoform --out
                 ${CMAKE_CURRENT_BINARY_DIR}/cli_turntable --turntable 4 --size 48)

# Frames a given box from a turned, raised three-quarter camera; fails when the view shows nothing,
# as when the camera looks past the box.
add_test(
    NAME cli_render_frame
    COMMAND
        isoform_cli render ${PROJECT_SOURCE_DIR}/examples/sample_scene.isoform --out
        ${CMAKE_CURRENT_BINARY_DIR}/cli_render_frame --views three_quarter --size 48 --yaw 40
        --pitch 15 --frame -80,-80,-20,80,80,80)

# Renders a scene whose only keys open a spot light, at two times; fails when both pictures are the
# same.
add_test(
    NAME cli_render_keyed_light
    COMMAND
        ${CMAKE_COMMAND} -DCLI=$<TARGET_FILE:isoform_cli>
        -DSCENE=${PROJECT_SOURCE_DIR}/examples/stage_light.isoform
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/cli_render_keyed_light -P
        ${CMAKE_CURRENT_SOURCE_DIR}/keyed_light_render.cmake)

# Path traces a tiny draft and removes its grain; fails when one of the noise removal's shaders does
# not compile.
add_test(
    NAME cli_render_denoised
    COMMAND
        isoform_cli render ${PROJECT_SOURCE_DIR}/examples/glass_demo.isoform --out
        ${CMAKE_CURRENT_BINARY_DIR}/cli_render_denoised --views front --size 32 --path-trace 8
        --denoise on)

# Draws the render-cost heat map; fails when the cost view's shader does not compile, as when the
# GPU clock's #extension line no longer comes first (#228).
add_test(NAME cli_render_cost
         COMMAND isoform_cli render ${PROJECT_SOURCE_DIR}/examples/glass_demo.isoform --out
                 ${CMAKE_CURRENT_BINARY_DIR}/cli_render_cost --views front --size 48 --cost)

# Places a Surface Map gizmo by hand, plays the Fix surface tool's click and seam drag, reads the
# surface part under a point and adds, changes and removes a decal, as an agent does; fails when one
# of them does not do what the editor does.
add_test(
    NAME cli_agent_surface_tools
    COMMAND
        ${CMAKE_COMMAND} -DCLI=$<TARGET_FILE:isoform_cli>
        -DIMAGE=${PROJECT_SOURCE_DIR}/docs/images/decal_car.jpg
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/cli_agent_surface_tools -P
        ${CMAKE_CURRENT_SOURCE_DIR}/cli_agent_tools.cmake)

# Searches the ready-made parts and adds one to a scene.
add_test(
    NAME cli_parts
    COMMAND
        ${CMAKE_COMMAND} -DCLI=$<TARGET_FILE:isoform_cli>
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/cli_parts -P ${CMAKE_CURRENT_SOURCE_DIR}/cli_parts.cmake)

# Saves a group as one of the user's own parts and puts it into another scene, as an agent does.
add_test(
    NAME cli_save_part
    COMMAND
        ${CMAKE_COMMAND} -DCLI=$<TARGET_FILE:isoform_cli>
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/cli_save_part -P
        ${CMAKE_CURRENT_SOURCE_DIR}/cli_save_part.cmake)

# Writes colours as in a colour picker and changes a scene twice, then takes both changes back;
# fails when a hex colour is read as another colour or a change cannot be undone.
add_test(
    NAME cli_scene_history
    COMMAND
        ${CMAKE_COMMAND} -DCLI=$<TARGET_FILE:isoform_cli>
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/cli_scene_history -P
        ${CMAKE_CURRENT_SOURCE_DIR}/cli_scene_history.cmake)

# Exports every example as a game asset with Auto Unwrap; fails when a texture layout has a triangle
# mirrored or lying on another one, or the export reports another problem with it (#337). Needs a
# GPU and takes a while, so CI leaves it out: run it after changing Auto Unwrap.
add_test(
    NAME cli_asset_uv_layout
    COMMAND
        ${CMAKE_COMMAND} -DCLI=$<TARGET_FILE:isoform_cli> -DEXAMPLES=${PROJECT_SOURCE_DIR}/examples
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/cli_asset_uv_layout -P
        ${CMAKE_CURRENT_SOURCE_DIR}/cli_asset_uv_layout.cmake)

# Exports the sports car of the decal car example on its own; fails when the mesh is not car sized,
# as when the export area stopped short of a shape built at real size and wrote a box (#340), or
# when a half space exports without saying that it never ends.
add_test(
    NAME cli_export_size
    COMMAND
        ${CMAKE_COMMAND} -DCLI=$<TARGET_FILE:isoform_cli>
        -DSCENE=${PROJECT_SOURCE_DIR}/examples/decal_car.isoform
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/cli_export_size -P
        ${CMAKE_CURRENT_SOURCE_DIR}/cli_export_size.cmake)

# Drops a part onto a ball and scatters copies over a floor; fails when the part does not touch or
# the same seed gives another arrangement.
add_test(
    NAME cli_place_on_ground
    COMMAND
        ${CMAKE_COMMAND} -DCLI=$<TARGET_FILE:isoform_cli>
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/cli_place_on_ground -P
        ${CMAKE_CURRENT_SOURCE_DIR}/cli_place_on_ground.cmake)

# Exports examples for printing at a coarse resolution; fails when a file is not one closed solid
# without crossing faces and loose bits (#332).
add_test(
    NAME cli_print_valid
    COMMAND
        ${CMAKE_COMMAND} -DCLI=$<TARGET_FILE:isoform_cli> -DEXAMPLES=${PROJECT_SOURCE_DIR}/examples
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/cli_print_valid -P
        ${CMAKE_CURRENT_SOURCE_DIR}/cli_print_valid.cmake)

# Exports a group of three shapes with separate pieces as GLB, textured OBJ and plain OBJ; fails
# when the file does not hold one mesh per object, named like the object.
add_test(
    NAME cli_export_objects
    COMMAND
        ${CMAKE_COMMAND} -DCLI=$<TARGET_FILE:isoform_cli>
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/cli_export_objects -P
        ${CMAKE_CURRENT_SOURCE_DIR}/cli_export_objects.cmake)

# Gives the retopology command options that do not fit together; fails when one is not refused.
add_test(
    NAME cli_retopology_options
    COMMAND
        ${CMAKE_COMMAND} -DCLI=$<TARGET_FILE:isoform_cli>
        -DSCENE=${PROJECT_SOURCE_DIR}/examples/sample_scene.isoform -P
        ${CMAKE_CURRENT_SOURCE_DIR}/cli_retopology_options.cmake)

# Compares the CPU distance of every example's objects with the GPU's; fails above 1e-3 mm plus
# float rounding, skipped without a GPU.
add_test(
    NAME cli_cpu_sdf_compare
    COMMAND
        ${CMAKE_COMMAND} -DCLI=$<TARGET_FILE:isoform_cli> -DEXAMPLES=${PROJECT_SOURCE_DIR}/examples
        -P ${CMAKE_CURRENT_SOURCE_DIR}/cli_cpu_sdf_compare.cmake)
set_tests_properties(cli_cpu_sdf_compare PROPERTIES SKIP_REGULAR_EXPRESSION "no GPU, skipped")

# Exports with the example plugin's PLY format; fails when the plugin does not load or writes
# nothing.
if(BUILD_EXAMPLE_PLUGINS)
    add_test(
        NAME cli_plugin_export
        COMMAND
            isoform_cli export ${PROJECT_SOURCE_DIR}/examples/sample_scene.isoform --format
            ply_points --plugins $<TARGET_FILE_DIR:isoform>/plugins --out
            ${CMAKE_CURRENT_BINARY_DIR}/plugin_export.ply --resolution 2)
endif()
