# Gives the retopology command options that do not fit together and fails when one is accepted or the
# message does not name it. Nothing is drawn, so this needs no GPU.
# Run with -DCLI=<isoform_cli> -DSCENE=<scene>.

function(expect_refused option)
    foreach(command retopology export-asset)
        execute_process(
            COMMAND ${CLI} ${command} ${SCENE} --part 1 --out refused.obj ${ARGN}
            RESULT_VARIABLE result
            OUTPUT_VARIABLE output
            ERROR_VARIABLE errors)
        string(FIND "${errors}" "${option} " position)
        if((result EQUAL 0) OR NOT (position EQUAL 0))
            message(FATAL_ERROR "${command} ${ARGN}: ${option} was not refused: ${result} ${errors}")
        endif()
    endforeach()
endfunction()

expect_refused(--weld --method fast --weld)
expect_refused(--tolerance --method adaptive --tolerance 1)
expect_refused(--segments --method fast --segments 16)
expect_refused(--error --error 0.1)
expect_refused(--weld --merged --weld)
expect_refused(--tolerance --tolerance 1 --budget 8000)
expect_refused(--budget --merged --budget 0)
expect_refused(--recipe --recipe --budget 0)
