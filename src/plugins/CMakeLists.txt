# Compiled plugins: the C interface (isoform_plugin.h), finding and loading the shared libraries of
# a plugins folder, and running what they register. No window or GPU, so the command line tool uses
# it too; the editor adds the menus and panels (src/editor/plugins).
add_library(
    plugins STATIC
    isoform_plugin.h
    pluginmanager.cpp
    pluginmanager.h
    pluginviews.cpp
    pluginviews.h
    sharedlibrary.cpp
    sharedlibrary.h)
target_include_directories(plugins PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(plugins PUBLIC core ${CMAKE_DL_LIBS})
