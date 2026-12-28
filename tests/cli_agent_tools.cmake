# Runs the command line paths an agent uses for surface maps and decals on a small cylinder and fails when one of them
# does not do what an artist gets in the editor: placing the Surface Map gizmo by hand, the Fix surface tool's click
# and seam drag, reading the surface part under a point, and adding, changing and removing a decal.
# Run with -DCLI=<isoform_cli> -DIMAGE=<picture> -DOUT=<folder>.

function(run_cli result_variable)
    execute_process(
        COMMAND ${CLI} ${ARGN} --json
        RESULT_VARIABLE result
        OUTPUT_VARIABLE output
        ERROR_VARIABLE errors)
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "isoform_cli ${ARGN} failed: ${result} ${errors}")
    endif()
    set(${result_variable} "${output}" PARENT_SCOPE)
endfunction()

macro(expect description)
    if(NOT (${ARGN}))
        message(FATAL_ERROR "${description}")
    endif()
endmacro()

file(REMOVE_RECURSE ${OUT})
file(MAKE_DIRECTORY ${OUT})
set(scene ${OUT}/cylinder.isoform)
file(WRITE ${scene} [=[
{"format": "isoform-scene", "version": 1, "objects": [
 {"id": 1, "kind": "shape", "operation": {"type": "union"},
  "shape": {"type": "cylinder", "values": {"radius": 10, "height": 40}}}]}
]=])

# the gizmo placed by hand keeps the given values
run_cli(placed surface-map ${scene} --part 1 --out ${OUT}/placed.isoform --mode along_curve --gizmo-position 1,2,3
        --gizmo-rotation 0,0,45 --gizmo-size 30,30,50 --bend 30)
string(JSON size_z GET "${placed}" gizmo_size 2)
string(JSON turn_z GET "${placed}" gizmo_rotation 2)
string(JSON bend GET "${placed}" bend)
expect("the gizmo size was not set: ${placed}" size_z EQUAL 50)
expect("the gizmo rotation was not set: ${placed}" turn_z EQUAL 45)
expect("the curve bend was not set: ${placed}" bend EQUAL 30)

# a click near the top starts the rows there; a seam drag onto the -X side moves the seam there
run_cli(fixed surface-map ${scene} --part 1 --out ${OUT}/fixed.isoform --mode cylinder --start-at 10,0,35
        --seam-at -10,0,20)
# (one point per call: a ";" would split the argument in CMake)
run_cli(probed surface-map ${OUT}/fixed.isoform --part 1 --probe 10,0,35)
string(JSON along GET "${probed}" points 0 along)
expect("the rows do not start near the clicked end: ${along} mm along" along LESS 20)
run_cli(probed surface-map ${OUT}/fixed.isoform --part 1 --probe -10,0,20)
string(JSON around GET "${probed}" points 0 around)
expect("the seam is not at the dragged point: around ${around}" (around LESS 0.02) OR (around GREATER 0.98))

# a decal: added on one side, moved, laid out in space with repeat, then removed with its layer
run_cli(mapped surface-map ${scene} --part 1 --out ${OUT}/mapped.isoform --mode box_by_surface)
run_cli(added decal ${OUT}/mapped.isoform --part 1 --image ${IMAGE} --out ${OUT}/decal.isoform --surface-part 0)
string(JSON layer GET "${added}" layer)
run_cli(moved decal ${OUT}/decal.isoform --part 1 --layer ${layer} --out ${OUT}/moved.isoform --at 3,4 --width 12)
string(JSON width GET "${moved}" width)
string(JSON part GET "${moved}" surface_part)
expect("the decal was not resized: ${moved}" width EQUAL 12)
expect("the decal lost its surface part: ${moved}" part EQUAL 0)
run_cli(spaced decal ${OUT}/moved.isoform --part 1 --layer ${layer} --out ${OUT}/spaced.isoform --projection front
        --repeat on)
string(JSON projection GET "${spaced}" projection)
expect("the projection did not change: ${spaced}" projection STREQUAL front)
run_cli(removed decal ${OUT}/spaced.isoform --part 1 --layer ${layer} --out ${OUT}/removed.isoform --remove)
file(READ ${OUT}/removed.isoform saved)
string(JSON layers LENGTH "${saved}" objects 0 material)
expect("the decal layer is still there: ${layers} layers" layers EQUAL 1)

# an image laid out in space needs no surface coordinates
run_cli(triplanar decal ${scene} --part 1 --image ${IMAGE} --out ${OUT}/triplanar.isoform --projection triplanar
        --repeat on)
