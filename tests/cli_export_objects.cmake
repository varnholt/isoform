# Exports a group of three shapes, two of the same name, and fails when a file does not hold one
# mesh per object with the object's name. Run with -DCLI=<isoform_cli> -DOUT=<folder>.

file(REMOVE_RECURSE ${OUT})
file(MAKE_DIRECTORY ${OUT})
set(scene ${OUT}/parts.isoform)
file(
    WRITE ${scene}
    [=[
{"format": "isoform-scene", "version": 1, "objects": [
 {"id": 1, "name": "Kit", "kind": "group", "operation": {"type": "union"}, "children": [
  {"id": 2, "name": "Base plate", "kind": "shape", "operation": {"type": "union"},
   "shape": {"type": "box", "values": {}}},
  {"id": 3, "name": "Foot", "kind": "shape", "operation": {"type": "union"},
   "shape": {"type": "cylinder", "values": {}}, "transform": {"position": [40, 0, 0]}},
  {"id": 4, "name": "Foot", "kind": "shape", "operation": {"type": "union"},
   "shape": {"type": "sphere", "values": {}}, "transform": {"position": [80, 0, 0]}}]}]}
]=])
set(expected "Base plate;Foot;Foot 2")

function(run_cli result_variable)
    execute_process(
        COMMAND ${CLI} ${ARGN} --part 1 --pieces --json
        RESULT_VARIABLE result
        OUTPUT_VARIABLE output
        ERROR_VARIABLE errors)
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "isoform_cli ${ARGN} failed: ${result} ${errors}")
    endif()
    set(${result_variable}
        "${output}"
        PARENT_SCOPE)
endfunction()

function(expect_names file)
    if(NOT "${ARGN}" STREQUAL "${expected}")
        message(FATAL_ERROR "${file} holds '${ARGN}' instead of '${expected}'")
    endif()
endfunction()

run_cli(
    report
    export-asset
    ${scene}
    --out
    ${OUT}/kit.glb
    --texture-size
    128)
set(names "")
string(JSON count LENGTH "${report}" objects)
math(EXPR last "${count} - 1")
foreach(index RANGE ${last})
    string(JSON name GET "${report}" objects ${index})
    list(APPEND names "${name}")
endforeach()
expect_names(kit.glb ${names})

# the names as an importer reads them from the OBJ files
run_cli(
    report
    export-asset
    ${scene}
    --out
    ${OUT}/textured.obj
    --texture-size
    128)
run_cli(report retopology ${scene} --out ${OUT}/plain.obj)
foreach(file textured plain)
    file(STRINGS ${OUT}/${file}.obj lines REGEX "^o ")
    list(TRANSFORM lines REPLACE "^o " "")
    expect_names(${file}.obj ${lines})
endforeach()

# every object of this group has a planned mesh, which leaves no budget to share out
file(
    WRITE ${OUT}/panels.isoform
    [=[
{"format": "isoform-scene", "version": 1, "objects": [
 {"id": 1, "name": "Panels", "kind": "group", "operation": {"type": "union"}, "children": [
  {"id": 2, "name": "Panel", "kind": "shape", "operation": {"type": "union"},
   "shape": {"type": "raised_panel", "values": {}}},
  {"id": 3, "name": "Drawn", "kind": "shape", "operation": {"type": "union"},
   "shape": {"type": "raised_outline", "values": {}}, "transform": {"position": [100, 0, 0]}}]}]}
]=])
run_cli(report retopology ${OUT}/panels.isoform --out ${OUT}/panels.obj)
file(STRINGS ${OUT}/panels.obj lines REGEX "^o ")
if(NOT "${lines}" STREQUAL "o Panel;o Drawn")
    message(FATAL_ERROR "panels.obj holds '${lines}'")
endif()
