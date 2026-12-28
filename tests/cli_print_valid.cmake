# Exports examples for printing at a coarse resolution and fails when a file is not one closed solid: open or
# shared edges, a face through another face, or loose bits next to the model (#332). The CLI checks the mesh itself
# and reports it; this test reads that report.
# Run with -DCLI=<isoform_cli> -DEXAMPLES=<examples folder> -DOUT=<folder>.

file(REMOVE_RECURSE ${OUT})
file(MAKE_DIRECTORY ${OUT})

# the noise rock and the bear folded thousands of faces, the toy plane's fan blades tore into loose crumbs
foreach(scene sample_scene noise_demo skeleton_bear toy_plane)
    execute_process(
        COMMAND ${CLI} export ${EXAMPLES}/${scene}.isoform --out ${OUT}/${scene}.stl --resolution 2 --json
        RESULT_VARIABLE result
        OUTPUT_VARIABLE output
        ERROR_VARIABLE errors)
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "${scene} did not export: ${result} ${errors}")
    endif()
    string(JSON watertight GET "${output}" watertight)
    string(JSON crossing GET "${output}" crossing_triangles)
    # hollow spaces inside the solid are fine, a second solid is a loose bit
    string(JSON solids GET "${output}" solids)
    if(NOT watertight OR NOT crossing EQUAL 0 OR NOT solids EQUAL 1)
        message(FATAL_ERROR "${scene} is not one closed solid: watertight ${watertight}, ${crossing} crossing faces, ${solids} solids")
    endif()
endforeach()
