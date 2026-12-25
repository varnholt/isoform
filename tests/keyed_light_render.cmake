# Keeps only the stage light's keys in examples/stage_light.isoform, renders it at two times and
# fails when the pictures are the same: the keyed spot cone and intensity did not reach the render.
# Run with -DCLI=<isoform_cli> -DSCENE=<stage_light.isoform> -DOUT=<folder>.

function(run_cli)
    execute_process(
        COMMAND ${CLI} ${ARGN}
        RESULT_VARIABLE result
        OUTPUT_QUIET)
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "isoform_cli ${ARGN} failed: ${result}")
    endif()
endfunction()

file(REMOVE_RECURSE ${OUT})
file(MAKE_DIRECTORY ${OUT})
set(lights_only ${OUT}/lights_only.isoform)
# part 2 is the ball, whose rust layer is keyed too
run_cli(key ${SCENE} --out ${lights_only} --part 2 --clear)
foreach(time 0 2)
    run_cli(render ${lights_only} --out ${OUT}/${time} --views front --size 64 --time ${time}
            --frame -30,-30,0,30,30,30)
endforeach()
execute_process(
    COMMAND ${CMAKE_COMMAND} -E compare_files ${OUT}/0/lights_only_front.png
            ${OUT}/2/lights_only_front.png
    RESULT_VARIABLE differs)
if(differs EQUAL 0)
    message(FATAL_ERROR "the renders at 0 s and 2 s are the same: the keyed light did not change them")
endif()
