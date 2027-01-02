# Saves two objects of a scene as a part, finds it, adds it to an empty scene and checks the copy. The part is removed
# again. Run with -DCLI=<isoform_cli> -DOUT=<folder>.

file(REMOVE_RECURSE ${OUT})
file(MAKE_DIRECTORY ${OUT})
set(SCENE ${OUT}/scene.isoform)
execute_process(COMMAND ${CLI} add-part --type washer --out ${SCENE})
execute_process(COMMAND ${CLI} add-part ${SCENE} --type metric_nut --at 0,0,10 --out ${SCENE})
set(first 1)
set(second 2)
string(RANDOM LENGTH 8 ALPHABET abcdefgh tag)
execute_process(
    COMMAND ${CLI} save-part ${SCENE} --part ${first} --part ${second} --name "Test ${tag}" --json
    OUTPUT_VARIABLE saved
    RESULT_VARIABLE result
    ERROR_VARIABLE errors)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "save-part failed: ${errors}")
endif()
string(JSON id GET "${saved}" id)
string(JSON part_file GET "${saved}" file)
execute_process(COMMAND ${CLI} parts ${tag} --json OUTPUT_VARIABLE found)
execute_process(COMMAND ${CLI} save-part ${SCENE} --part ${first} --name "test ${tag}" RESULT_VARIABLE again ERROR_QUIET)
execute_process(COMMAND ${CLI} add-part --type ${id} --at 1,2,3 --out ${OUT}/copy.isoform RESULT_VARIABLE result ERROR_VARIABLE errors)
file(REMOVE ${part_file})

string(JSON listed GET "${found}" parts 0 id)
if(NOT listed STREQUAL id)
    message(FATAL_ERROR "the part is not found by its name: ${found}")
endif()
if(again EQUAL 0)
    message(FATAL_ERROR "a second part got the same name")
endif()
if(NOT result EQUAL 0)
    message(FATAL_ERROR "add-part failed: ${errors}")
endif()
file(READ ${OUT}/copy.isoform text)
string(JSON name GET "${text}" objects 0 name)
string(JSON count LENGTH "${text}" objects 0 children)
if(NOT name STREQUAL "Test ${tag}" OR NOT count EQUAL 2)
    message(FATAL_ERROR "the copy is not the part: ${text}")
endif()
