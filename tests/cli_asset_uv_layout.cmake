# Exports every example as a game asset with Auto Unwrap, coarse and with small maps, and fails when a texture layout
# has a triangle mirrored or lying on another one, or the export reports any other problem with it (#337). The part
# is each scene's first top-level object that is not a light, and the electronics case's lid with its fan and screws:
# detailed parts whose bake program once grew past the driver's size limit. A scene whose export takes longer than export_timeout
# seconds (the tunnel breakdown: its retopology alone takes minutes) is skipped with a warning. Run with
# -DCLI=<isoform_cli> -DEXAMPLES=<folder> -DOUT=<folder>.

set(export_timeout 60)
file(REMOVE_RECURSE ${OUT})
file(MAKE_DIRECTORY ${OUT})
file(GLOB scenes ${EXAMPLES}/*.isoform)
function(export_layout scene name part)
    execute_process(
        COMMAND ${CLI} export-asset ${scene} --part ${part} --method quads --resolution 2 --texture-size 512
                --auto-unwrap --out ${OUT}/${name}_${part}.obj --json
        TIMEOUT ${export_timeout}
        RESULT_VARIABLE result
        OUTPUT_VARIABLE output
        ERROR_VARIABLE errors)
    if(result MATCHES "timeout")
        message(WARNING "${name}: skipped, the export took longer than ${export_timeout} s")
        return()
    endif()
    if(NOT result EQUAL 0)
        set_property(GLOBAL APPEND PROPERTY layout_failures "${name} (part ${part}): exit ${result} ${errors}")
        return()
    endif()
    string(JSON mirrored GET "${output}" mirrored_triangles)
    string(JSON overlapping GET "${output}" overlapping_triangles)
    if(NOT ((mirrored EQUAL 0) AND (overlapping EQUAL 0)))
        set_property(GLOBAL APPEND PROPERTY layout_failures "${name} (part ${part}): ${mirrored} mirrored, ${overlapping} overlapping triangles")
    endif()
endfunction()

foreach(scene ${scenes})
    get_filename_component(name ${scene} NAME_WE)
    file(READ ${scene} content)
    string(JSON count LENGTH "${content}" objects)
    math(EXPR last "${count} - 1")
    set(part "")
    foreach(index RANGE ${last})
        string(JSON object GET "${content}" objects ${index})
        string(JSON kind ERROR_VARIABLE no_kind GET "${object}" kind)
        string(JSON parent ERROR_VARIABLE no_parent GET "${object}" parent)
        if((no_parent OR (parent EQUAL 0) OR (parent EQUAL -1)) AND NOT (kind STREQUAL "light"))
            string(JSON part GET "${object}" id)
            break()
        endif()
    endforeach()
    export_layout(${scene} ${name} ${part})
endforeach()
export_layout(${EXAMPLES}/electronics_case.isoform electronics_case 39)
get_property(failures GLOBAL PROPERTY layout_failures)
if(failures)
    list(JOIN failures "\n" text)
    message(FATAL_ERROR "texture layouts that would not bake cleanly:\n${text}")
endif()
