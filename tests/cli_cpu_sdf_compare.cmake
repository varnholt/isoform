# Compares the CPU distance (src/cpusdf) with the GPU's for every example scene; fails when an object differs by more
# than the tolerance of isoform_cli cpu-sdf-compare. Without a GPU the CLI says so and the test is skipped.
# Run with -DCLI=<isoform_cli> -DEXAMPLES=<examples folder>.

file(GLOB scenes ${EXAMPLES}/*.isoform)
set(failures "")
foreach(scene ${scenes})
    execute_process(COMMAND ${CLI} cpu-sdf-compare ${scene} RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors)
    message("${scene}\n${output}${errors}")
    if(result EQUAL 77)
        message("no GPU, skipped")
        return()
    endif()
    if(NOT result EQUAL 0)
        list(APPEND failures ${scene})
    endif()
endforeach()
if(failures)
    message(FATAL_ERROR "CPU and GPU distances differ in: ${failures}")
endif()
