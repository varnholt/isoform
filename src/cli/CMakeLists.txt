# The headless command line tool: lists the node library, checks scene files and renders them to PNG
# views with the viewport's renderer on a hidden window. tools/mcp wraps it for agents.
add_executable(
    isoform_cli
    animationcommands.cpp
    animationcommands.h
    curvetubecommand.cpp
    curvetubecommand.h
    main.cpp
    nodelisting.cpp
    nodelisting.h
    offscreencontext.cpp
    offscreencontext.h
    plugincommands.cpp
    plugincommands.h
    pointtext.cpp
    pointtext.h
    repeatcommand.cpp
    repeatcommand.h
    sceneviews.cpp
    sceneviews.h
    shadowboxcommand.cpp
    shadowboxcommand.h)
# stb_image_write ships with GLFW
target_include_directories(isoform_cli PRIVATE ${glfw_SOURCE_DIR}/deps)
# asset: the UV unwrap of export-asset
target_link_libraries(isoform_cli PRIVATE gpu fast_gpu asset plugins)
