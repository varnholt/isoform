# Example compiled plugins. They build into the plugins folder next to the editor, so Isoform loads
# them at its next start. A plugin needs nothing but src/plugins/isoform_plugin.h.
function(add_example_plugin name)
    add_library(${name} MODULE ${ARGN})
    target_include_directories(${name} PRIVATE ${PROJECT_SOURCE_DIR}/src/plugins)
    set_target_properties(
        ${name}
        PROPERTIES PREFIX ""
                   C_VISIBILITY_PRESET hidden
                   LIBRARY_OUTPUT_DIRECTORY $<TARGET_FILE_DIR:isoform>/plugins
                   RUNTIME_OUTPUT_DIRECTORY $<TARGET_FILE_DIR:isoform>/plugins)
    add_dependencies(isoform ${name})
endfunction()

add_example_plugin(ply_points ply_points/ply_points.c)
