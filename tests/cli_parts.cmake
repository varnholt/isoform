# Searches the parts and adds one to a scene the way an agent does, then checks the scene holds what was asked for and
# that a wrong setting is refused. Run with -DCLI=<isoform_cli> -DOUT=<folder>.

file(REMOVE_RECURSE ${OUT})
file(MAKE_DIRECTORY ${OUT})
execute_process(COMMAND ${CLI} parts allen m8 --json OUTPUT_VARIABLE found RESULT_VARIABLE result)
string(JSON id GET "${found}" parts 0 id)
string(JSON size GET "${found}" parts 0 parameters 0 asked_for)
if(NOT result EQUAL 0 OR NOT size STREQUAL "M8")
    message(FATAL_ERROR "parts allen m8: ${found}")
endif()

set(scene ${OUT}/screw.isoform)
execute_process(
    COMMAND ${CLI} add-part --type ${id} --out ${scene} --set size=m8 --set shaft_length=30 --set threaded=off
            --at 1,2,3 --name "Lid screw" --json
    RESULT_VARIABLE result
    ERROR_VARIABLE errors)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "add-part failed: ${errors}")
endif()
file(READ ${scene} text)
string(JSON name GET "${text}" objects 0 name)
string(JSON size GET "${text}" objects 0 shape values size)
string(JSON shaft GET "${text}" objects 0 shape values shaft_length)
string(JSON height GET "${text}" objects 0 transform position 2)
if(NOT name STREQUAL "Lid screw" OR NOT size EQUAL 6 OR NOT shaft EQUAL 30 OR NOT height EQUAL 3)
    message(FATAL_ERROR "the scene does not hold the part as asked: ${text}")
endif()

execute_process(COMMAND ${CLI} add-part --type ${id} --out ${OUT}/bad.isoform --set size=M7 RESULT_VARIABLE result ERROR_QUIET)
if(result EQUAL 0 OR EXISTS ${OUT}/bad.isoform)
    message(FATAL_ERROR "a size that does not exist was accepted")
endif()
