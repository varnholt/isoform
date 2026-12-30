# Drops a turned, scaled member of a group onto a ball and scatters copies over a floor: the dropped part has to touch the
# ball exactly, and the same seed has to give the same scene. Needs a GPU, so CI leaves it out.
# Run with -DCLI=<isoform_cli> -DOUT=<folder>.

file(REMOVE_RECURSE ${OUT})
file(MAKE_DIRECTORY ${OUT})

function(run_cli)
    execute_process(
        COMMAND ${CLI} ${ARGN}
        RESULT_VARIABLE result
        OUTPUT_VARIABLE output
        ERROR_VARIABLE errors)
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "${ARGN} failed: ${output}${errors}")
    endif()
endfunction()

# a ball of radius 10 in the origin; above it, 12 mm to the side, one of radius 5 made twice as large by its group,
# which also turns it upside down
file(
    WRITE ${OUT}/scene.isoform
    [=[{"format": "isoform-scene", "version": 1, "next_id": 5, "objects": [
{"id": 1, "name": "Ball", "operation": {"type": "union"}, "shape": {"type": "sphere", "values": {"radius": 10}}},
{"id": 2, "name": "Group", "kind": "group", "operation": {"type": "union"},
 "transform": {"position": [12, 0, 90], "rotation_degrees": [180, 0, 0], "scale": [2, 2, 2]}, "children": [
 {"id": 3, "name": "Small", "operation": {"type": "union"}, "shape": {"type": "sphere", "values": {"radius": 5}}}]},
{"id": 4, "name": "Floor", "operation": {"type": "union"}, "transform": {"position": [0, 0, -200]},
 "shape": {"type": "box", "values": {"box_length": 200, "width": 200, "height": 10}}}]}]=])
run_cli(drop ${OUT}/scene.isoform --part 3 --out ${OUT}/dropped.isoform)
file(READ ${OUT}/dropped.isoform document)
string(JSON height GET "${document}" objects 1 children 0 transform position 2)
# two balls of radius 10, 12 mm apart sideways, touch 16 mm above each other: (90 - 16) / 2 = 37 in the turned group
if((height LESS 36.99) OR (height GREATER 37.01))
    message(FATAL_ERROR "the dropped ball is at ${height} in its group, not at 37")
endif()

foreach(name first second)
    run_cli(scatter ${OUT}/scene.isoform --part 1 --on 4 --count 12 --seed 7 --out ${OUT}/${name}.isoform)
endforeach()
file(SHA256 ${OUT}/first.isoform first)
file(SHA256 ${OUT}/second.isoform second)
if(NOT first STREQUAL second)
    message(FATAL_ERROR "the same seed gave two arrangements")
endif()
