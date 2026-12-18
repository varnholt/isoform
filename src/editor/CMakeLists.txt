# Turns a font file into a generated source file holding its bytes (see cmake/embed_file.cmake), so
# the editor runs without the font files next to it.
set(EMBEDDED_FONT_DIR ${PROJECT_BINARY_DIR}/embedded)
function(embed_font input symbol)
    set(output ${EMBEDDED_FONT_DIR}/${symbol}.cpp)
    add_custom_command(
        OUTPUT ${output}
        COMMAND ${CMAKE_COMMAND} -DINPUT=${input} -DOUTPUT=${output} -DSYMBOL=${symbol} -P
                ${PROJECT_SOURCE_DIR}/cmake/embed_file.cmake
        DEPENDS ${input} ${PROJECT_SOURCE_DIR}/cmake/embed_file.cmake
        COMMENT "Embedding ${symbol}")
    set(EMBEDDED_FONT_SOURCES
        ${EMBEDDED_FONT_SOURCES} ${output}
        PARENT_SCOPE)
endfunction()
embed_font(${inter_font_SOURCE_DIR}/extras/ttf/Inter-Regular.ttf interRegularFont)
embed_font(${inter_font_SOURCE_DIR}/extras/ttf/Inter-SemiBold.ttf interSemiBoldFont)
embed_font(${icon_font_SOURCE_DIR}/fa-solid-900.ttf iconSolidFont)

# Dear ImGui with the GLFW and OpenGL 3 backends, plus ImGuizmo for the transform gizmo and the view
# cube. ImGuizmo's own targets are not used, so it builds against this exact ImGui.
add_library(
    imgui_lib STATIC
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/imgui_demo.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_glfw.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp
    ${imgui_SOURCE_DIR}/misc/cpp/imgui_stdlib.cpp
    ${imguizmo_SOURCE_DIR}/src/ImGuizmo.cpp)
target_include_directories(
    imgui_lib PUBLIC ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends ${imgui_SOURCE_DIR}/misc/cpp
                     ${imguizmo_SOURCE_DIR}/src ${icon_font_headers_SOURCE_DIR})
target_link_libraries(imgui_lib PUBLIC glfw OpenGL::GL)

# The program: main.cpp starts the window and the loop, everything else is the editor.
add_executable(
    isoform WIN32
    ${EMBEDDED_FONT_SOURCES}
    ${PROJECT_SOURCE_DIR}/src/main.cpp
    commands.cpp
    commands.h
    createpanel.cpp
    createpanel.h
    defaultscene.cpp
    defaultscene.h
    document.cpp
    document.h
    editor.cpp
    editor.h
    editorcontext.h
    filedialog.cpp
    filedialog.h
    logwindow.cpp
    logwindow.h
    mainmenu.cpp
    mainmenu.h
    modifypanel.cpp
    modifypanel.h
    orbitcamera.cpp
    orbitcamera.h
    outlinerpanel.cpp
    outlinerpanel.h
    scenecommands.cpp
    scenecommands.h
    settings.cpp
    settings.h
    shadertoydialog.cpp
    shadertoydialog.h
    shortcutswindow.cpp
    shortcutswindow.h
    snapshot.cpp
    snapshot.h
    statusbar.cpp
    statusbar.h
    stlexportdialog.cpp
    stlexportdialog.h
    theme.cpp
    theme.h
    toolbar.cpp
    toolbar.h
    viewportpanel.cpp
    viewportpanel.h
    widgets.cpp
    widgets.h)
target_link_libraries(isoform PRIVATE core gpu imgui_lib)
if(MSVC)
    # A WIN32 program without a console window that still starts in main().
    target_link_options(isoform PRIVATE /ENTRY:mainCRTStartup)
endif()
