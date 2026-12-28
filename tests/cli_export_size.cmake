# Exports the sports car from the decal car example on its own and fails when the mesh is not car sized, as when the
# export area stopped short of a shape built at real size and wrote a box instead (#340). Also fails when a shape that
# never ends exports without a clear message.
# Run with -DCLI=<isoform_cli> -DSCENE=<decal_car.isoform> -DOUT=<folder>.

file(REMOVE_RECURSE ${OUT})
file(MAKE_DIRECTORY ${OUT})

# the car alone: every other object of the example is left out
file(READ ${SCENE} document)
string(JSON object_count LENGTH "${document}" objects)
math(EXPR last "${object_count} - 1")
set(car "")
foreach(index RANGE ${last})
    string(JSON id GET "${document}" objects ${index} id)
    if(id EQUAL 1)
        string(JSON car GET "${document}" objects ${index})
    endif()
endforeach()
if(car STREQUAL "")
    message(FATAL_ERROR "the example has no part 1")
endif()
string(JSON document SET "${document}" objects "[${car}]")
file(WRITE ${OUT}/car.isoform "${document}")

execute_process(
    COMMAND ${CLI} export ${OUT}/car.isoform --out ${OUT}/car.stl --resolution 10 --json
    RESULT_VARIABLE result
    OUTPUT_VARIABLE output
    ERROR_VARIABLE errors)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "the car did not export: ${result} ${errors}")
endif()
# the car is 4.8 m long, about 2.3 m wide with its mirrors and 1.3 m tall
string(JSON width GET "${output}" size_mm 0)
string(JSON length GET "${output}" size_mm 1)
string(JSON height GET "${output}" size_mm 2)
foreach(check "length;4500;5000" "width;2100;2500" "height;1200;1450")
    list(GET check 0 side)
    list(GET check 1 low)
    list(GET check 2 high)
    if((${${side}} LESS ${low}) OR (${${side}} GREATER ${high}))
        message(FATAL_ERROR "the exported car is ${width} x ${length} x ${height} mm, its ${side} not ${low} to ${high}")
    endif()
endforeach()

# a half space never ends: the export says so instead of writing a box
file(WRITE ${OUT}/endless.isoform [=[
{"format": "isoform-scene", "version": 1, "objects": [
 {"id": 1, "kind": "shape", "operation": {"type": "union"}, "shape": {"type": "half_space", "values": {}}}]}
]=])
execute_process(
    COMMAND ${CLI} export ${OUT}/endless.isoform --out ${OUT}/endless.stl --resolution 10
    RESULT_VARIABLE result
    OUTPUT_QUIET
    ERROR_VARIABLE errors)
if(result EQUAL 0)
    message(FATAL_ERROR "a half space exported without a message")
endif()
if(NOT errors MATCHES "never ends")
    message(FATAL_ERROR "a half space did not say that it never ends: ${errors}")
endif()
