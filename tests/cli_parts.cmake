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

# a hole is subtracted, right after the object it is asked to drill
execute_process(COMMAND ${CLI} add-part ${scene} --type washer --out ${scene} RESULT_VARIABLE result ERROR_VARIABLE errors)
execute_process(COMMAND ${CLI} add-part ${scene} --type clearance_hole --after 1 --out ${scene} RESULT_VARIABLE result
                ERROR_VARIABLE errors)
file(READ ${scene} text)
string(JSON kind GET "${text}" objects 1 shape type)
string(JSON operation GET "${text}" objects 1 operation type)
if(NOT kind STREQUAL "clearance_hole" OR NOT operation STREQUAL "subtract")
    message(FATAL_ERROR "the hole does not cut the first object: ${errors} ${text}")
endif()

# a pattern goes on the shape it is told to; the washer now stands last
execute_process(COMMAND ${CLI} add-part ${scene} --type round_holes --on 2 --set strength=-3 --set diameter=2 --out ${scene}
                RESULT_VARIABLE result ERROR_VARIABLE errors)
file(READ ${scene} text)
string(JSON kind GET "${text}" objects 2 modifiers 0 pattern type)
if(NOT result EQUAL 0 OR NOT kind STREQUAL "round_holes")
    message(FATAL_ERROR "the pattern is not on the washer: ${errors} ${text}")
endif()

# an outline cut takes its points as text; two points are no outline.
execute_process(COMMAND ${CLI} add-part ${scene} --type outline_seam --set "points=0,0;40,0,5;20,30,-1" --out ${scene}
                RESULT_VARIABLE result ERROR_VARIABLE errors)
file(READ ${scene} text)
string(JSON count LENGTH "${text}" objects 3 shape values points)
string(JSON rounding GET "${text}" objects 3 shape values points 1 2)
if(NOT result EQUAL 0 OR NOT count EQUAL 3 OR NOT rounding EQUAL 5)
    message(FATAL_ERROR "the seam does not follow the points: ${errors} ${text}")
endif()
execute_process(COMMAND ${CLI} add-part --type outline_seam --set "points=0,0;40,0" --out ${OUT}/bad.isoform
                RESULT_VARIABLE result ERROR_QUIET)
if(result EQUAL 0 OR EXISTS ${OUT}/bad.isoform)
    message(FATAL_ERROR "an outline of two points was accepted")
endif()

# a rope is drawn from point to point; a washer is not.
execute_process(COMMAND ${CLI} add-part --type rope --from 0,0,10 --to 0,60,10 --out ${OUT}/rope.isoform
                RESULT_VARIABLE result ERROR_VARIABLE errors)
file(READ ${OUT}/rope.isoform text)
string(JSON span GET "${text}" objects 0 shape values span)
string(JSON middle GET "${text}" objects 0 transform position 1)
if(NOT result EQUAL 0 OR NOT span EQUAL 60 OR NOT middle EQUAL 30)
    message(FATAL_ERROR "the rope does not reach from point to point: ${errors} ${text}")
endif()
execute_process(COMMAND ${CLI} add-part --type washer --from 0,0,0 --to 9,0,0 --out ${OUT}/bad.isoform
                RESULT_VARIABLE result ERROR_QUIET)
if(result EQUAL 0 OR EXISTS ${OUT}/bad.isoform)
    message(FATAL_ERROR "a washer was drawn from point to point")
endif()
