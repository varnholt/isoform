# Runs the command line paths an agent uses to colour and change a scene, and fails when a colour written as in a
# colour picker does not end up as the colour shown, or when a change a command made cannot be taken back.
# Run with -DCLI=<isoform_cli> -DOUT=<folder>.

function(run_cli result_variable)
    execute_process(
        COMMAND ${CLI} ${ARGN} --json
        RESULT_VARIABLE result
        OUTPUT_VARIABLE output
        ERROR_VARIABLE errors)
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "isoform_cli ${ARGN} failed: ${result} ${output} ${errors}")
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
set(scene ${OUT}/ball.isoform)
file(WRITE ${scene} [=[
{"format": "isoform-scene", "version": 1, "objects": [
 {"id": 1, "kind": "shape", "operation": {"type": "union"},
  "shape": {"type": "sphere", "values": {"radius": 10}},
  "material": [{"look": {"type": "basic", "values": {"color": "#ff8800"}}}]}]}
]=])

# a hex colour in the scene file is the colour validate shows
run_cli(checked validate ${scene})
string(JSON hex GET "${checked}" colors 0 hex)
expect("the scene's #ff8800 came out as ${hex}" hex STREQUAL "#ff8800")

# a colour key in hex, then a second change to the same file
run_cli(keyed key ${scene} --out ${scene} --part 1 --target material.0.color --key "0:#000080" --key "1:#ff8800")
file(READ ${scene} first_change)
run_cli(timed key ${scene} --out ${scene} --duration 3)
file(READ ${scene} second_change)
string(JSON duration GET "${second_change}" animation duration)
expect("the duration did not change: ${duration}" duration EQUAL 3)

# undo takes the changes back one by one
run_cli(listed undo ${scene} --list)
string(JSON kept LENGTH "${listed}" earlier_versions)
expect("two earlier versions should be kept, not ${kept}" kept EQUAL 2)
run_cli(undone undo ${scene})
file(READ ${scene} restored)
expect("undo did not put back the scene before the last change" "${restored}" STREQUAL "${first_change}")
string(JSON kept_at GET "${undone}" replaced_version_kept_at)
file(READ ${kept_at} replaced)
expect("the replaced scene was not kept" "${replaced}" STREQUAL "${second_change}")
run_cli(undone undo ${scene})
file(READ ${scene} restored)
string(FIND "${restored}" "#ff8800" hex_kept)
expect("the second undo did not restore the hand-written scene" NOT hex_kept EQUAL -1)
