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
embed_font(${INTER_FONT_DIR}/Inter-Regular.ttf interRegularFont)
embed_font(${INTER_FONT_DIR}/Inter-SemiBold.ttf interSemiBoldFont)
embed_font(${CODE_FONT_DIR}/JetBrainsMono-Regular.ttf codeFontFile)
embed_font(${ICON_FONT_DIR}/fa-solid-900.ttf iconSolidFont)
# the icons made in Isoform, one picture per style; the target "icons" draws them again
foreach(style Porcelain Melt Clay Pearl)
    embed_font(${PROJECT_SOURCE_DIR}/resources/icons/sheets/${style}.png icons${style})
endforeach()
embed_font(${PROJECT_SOURCE_DIR}/resources/icons/sheets/icons.json iconsLayout)
# the program's icon as a picture, for the About window
embed_font(${PROJECT_SOURCE_DIR}/resources/isoform_icon.png appIconPicture)

# The code editor is written for ImGui 1.92 and later. This makes a copy that works with the version
# used here: it has no font scale of its own (sizes follow the font, 15 pixels at 100 %) and tells
# the system less about where text is typed.
file(READ ${texteditor_SOURCE_DIR}/TextEditor.cpp TEXT_EDITOR_CODE)
string(REPLACE "style.FontScaleDpi" "ImGui::GetFontSize() / 15.0f" TEXT_EDITOR_CODE
               "${TEXT_EDITOR_CODE}")
string(REPLACE "ImGui::GetStyle().FontScaleDpi" "ImGui::GetFontSize() / 15.0f" TEXT_EDITOR_CODE
               "${TEXT_EDITOR_CODE}")
string(REPLACE "context->PlatformImeData.WantTextInput = true;" "" TEXT_EDITOR_CODE
               "${TEXT_EDITOR_CODE}")
string(REPLACE "context->PlatformImeData.ViewportId = ImGui::GetCurrentWindow()->Viewport->ID;" ""
               TEXT_EDITOR_CODE "${TEXT_EDITOR_CODE}")
file(CONFIGURE OUTPUT ${PROJECT_BINARY_DIR}/texteditor/TextEditor.cpp CONTENT "@TEXT_EDITOR_CODE@"
     @ONLY)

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
    ${imguizmo_SOURCE_DIR}/src/ImGuizmo.cpp
    ${PROJECT_BINARY_DIR}/texteditor/TextEditor.cpp)
target_include_directories(
    imgui_lib PUBLIC ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends ${imgui_SOURCE_DIR}/misc/cpp
                     ${imguizmo_SOURCE_DIR}/src ${texteditor_SOURCE_DIR} ${ICON_FONT_HEADERS_DIR})
target_link_libraries(imgui_lib PUBLIC glfw OpenGL::GL)

# Everything of the editor except main.cpp, as a library, so the module folders (asset, voxel,
# plugins) add their panels and tools by simply placing sources there.
file(
    GLOB
    EDITOR_SOURCES
    CONFIGURE_DEPENDS
    ${CMAKE_CURRENT_SOURCE_DIR}/*.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/*.h
    ${CMAKE_CURRENT_SOURCE_DIR}/asset/*.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/asset/*.h
    ${CMAKE_CURRENT_SOURCE_DIR}/voxel/*.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/voxel/*.h
    ${CMAKE_CURRENT_SOURCE_DIR}/plugins/*.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/plugins/*.h)
# the panels of a module that is not built (the browser has no compiled plugins) are left out
foreach(module asset plugins)
    if(NOT TARGET ${module})
        list(FILTER EDITOR_SOURCES EXCLUDE REGEX "/editor/${module}/")
    endif()
endforeach()
add_library(editor STATIC ${EDITOR_SOURCES})

target_link_libraries(editor PUBLIC core gpu imgui_lib)

# Modules that are not in the tree yet get empty registration functions (moduleplaceholders.cpp).
foreach(module asset plugins)
    if(TARGET ${module})
        target_link_libraries(editor PUBLIC ${module})
    endif()
endforeach()
# PUBLIC: retopologypanel.h has members only with the asset module, so everything that includes the
# editor's headers (main.cpp too) must see the same class layout, or the program writes past the end
# of the Editor.
if(TARGET asset)
    target_compile_definitions(editor PUBLIC HAVE_ASSET_MODULE)
endif()
# the voxel module lives in voxel/ inside the editor (sculpting needs the editor's panels and tools)
file(GLOB VOXEL_MODULE_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/voxel/*.cpp)
if(VOXEL_MODULE_SOURCES)
    target_compile_definitions(editor PRIVATE HAVE_VOXEL_MODULE)
endif()
if(TARGET plugins)
    target_compile_definitions(editor PRIVATE HAVE_PLUGIN_MODULE)
endif()

# The program: main.cpp starts the window and the loop.
add_executable(isoform WIN32 ${EMBEDDED_FONT_SOURCES} ${PROJECT_SOURCE_DIR}/src/main.cpp)
target_link_libraries(isoform PRIVATE editor fast_gpu)
if(WIN32)
    target_sources(isoform PRIVATE isoform.rc)
    target_include_directories(isoform PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    set(icon_file "${CMAKE_CURRENT_SOURCE_DIR}/isoform.ico")
    set_source_files_properties(isoform.rc PROPERTIES OBJECT_DEPENDS "${icon_file}")
endif()
if(APPLE)
    # an app bundle, Isoform.app, that Finder starts
    set_target_properties(
        isoform
        PROPERTIES MACOSX_BUNDLE TRUE
                   OUTPUT_NAME Isoform
                   MACOSX_BUNDLE_INFO_PLIST ${CMAKE_CURRENT_SOURCE_DIR}/Info.plist.in
                   MACOSX_BUNDLE_BUNDLE_NAME Isoform
                   MACOSX_BUNDLE_GUI_IDENTIFIER io.github.varnholt.isoform
                   MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION}
                   MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION})
endif()
if(MSVC)
    # A WIN32 program without a console window that still starts in main().
    target_link_options(isoform PRIVATE /ENTRY:mainCRTStartup)
endif()
if(EMSCRIPTEN)
    # A page with a full-window canvas. The example scenes are built in (isoform.data); files are
    # picked and downloaded through the page's own file system (browserfiles.cpp).
    set_target_properties(isoform PROPERTIES SUFFIX ".html")
    target_link_options(
        isoform
        PRIVATE
        --shell-file
        ${PROJECT_SOURCE_DIR}/web/shell.html
        --preload-file
        ${PROJECT_SOURCE_DIR}/examples@/examples
        -sEXPORTED_RUNTIME_METHODS=FS,stringToNewUTF8,UTF8ToString
        -sEXPORTED_FUNCTIONS=_main,_free)
    set_property(
        TARGET isoform
        APPEND
        PROPERTY LINK_DEPENDS ${PROJECT_SOURCE_DIR}/web/shell.html)
    add_custom_command(
        TARGET isoform
        POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                ${PROJECT_SOURCE_DIR}/web/coi-serviceworker.js $<TARGET_FILE_DIR:isoform>)
endif()
