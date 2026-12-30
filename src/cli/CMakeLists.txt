# The headless command line tool: lists the node library, checks scene files and renders them to PNG
# views with the viewport's renderer on a hidden window. tools/mcp wraps it for agents.
add_executable(
    isoform_cli
    animationcommands.cpp
    animationcommands.h
    arguments.cpp
    arguments.h
    autoskeletoncommand.cpp
    commandhelpers.cpp
    commandhelpers.h
    commands.h
    cpusdfcommand.cpp
    curvetubecommand.cpp
    curvetubecommand.h
    decalcommand.cpp
    drivecommand.cpp
    exportcommand.cpp
    keycommand.cpp
    main.cpp
    nodecheckcommand.cpp
    nodelisting.cpp
    nodelisting.h
    objcommand.cpp
    offscreencontext.cpp
    offscreencontext.h
    partscommand.cpp
    partscommand.h
    placecameracommand.cpp
    placecommand.cpp
    placecommand.h
    plugincommands.cpp
    plugincommands.h
    pointtext.cpp
    pointtext.h
    printcheckcommand.cpp
    rendercommand.cpp
    repeatcommand.cpp
    repeatcommand.h
    retopologycommand.cpp
    sceneviews.cpp
    sceneviews.h
    sculptcommand.cpp
    shadertoycommand.cpp
    shadowboxcommand.cpp
    shadowboxcommand.h
    skycommand.cpp
    surfacemapcommand.cpp
    watercommand.cpp
    wearcommand.cpp)
# stb_image_write ships with GLFW
target_include_directories(isoform_cli PRIVATE ${glfw_SOURCE_DIR}/deps)
# asset: the UV unwrap of export-asset
target_link_libraries(isoform_cli PRIVATE gpu fast_gpu asset plugins cpusdf)
