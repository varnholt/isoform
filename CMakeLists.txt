cmake_minimum_required(VERSION 3.25)
project(
    isoform
    VERSION 0.6.2
    LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set_property(GLOBAL PROPERTY USE_FOLDERS ON)

# Clang fuses a * b + c into one rounding on ARM (Apple Silicon); MSVC and GCC on x86-64 do not. The
# fused result differs in the last bit, and where a surface lies exactly on grid samples that flips
# signs and changes meshes. Keeping every platform on separate roundings makes them compute the same
# numbers.
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    add_compile_options(-ffp-contract=off)
endif()

option(BUILD_TESTS "Build the unit tests" ON)
option(BUILD_EXAMPLE_PLUGINS "Build the example compiled plugins in plugins/examples" ON)

include(FetchContent)
set(FETCHCONTENT_QUIET ON)

FetchContent_Declare(nlohmann_json
                     URL https://github.com/nlohmann/json/releases/download/v3.11.3/json.tar.xz)
FetchContent_Declare(
    glm
    GIT_REPOSITORY https://github.com/g-truc/glm.git
    GIT_TAG 1.0.1
    GIT_SHALLOW TRUE)
FetchContent_Declare(
    glfw
    GIT_REPOSITORY https://github.com/glfw/glfw.git
    GIT_TAG 3.4
    GIT_SHALLOW TRUE)
FetchContent_Declare(
    imgui
    GIT_REPOSITORY https://github.com/ocornut/imgui.git
    GIT_TAG v1.91.9b-docking
    GIT_SHALLOW TRUE)
FetchContent_Declare(
    imguizmo
    GIT_REPOSITORY https://github.com/CedricGuillemet/ImGuizmo.git
    GIT_TAG master
    GIT_SHALLOW TRUE
    # only the sources are used (src/editor/CMakeLists.txt); its own CMake project builds extras
    SOURCE_SUBDIR no_cmake_project)
# the Creator's code editor (MIT); only its sources are used, like ImGuizmo's
FetchContent_Declare(
    texteditor
    GIT_REPOSITORY https://github.com/goossens/ImGuiColorTextEdit.git
    GIT_TAG v1.93.1
    GIT_SHALLOW TRUE
    SOURCE_SUBDIR no_cmake_project)

# Editor fonts are kept in the repository (external/), so a build does not depend on their download
# hosts: Inter (SIL OFL 1.1) for text, JetBrains Mono (SIL OFL 1.1) for code, Font Awesome 6 Free
# Solid (SIL OFL 1.1) for icons and IconFontCppHeaders (zlib) for the icon code point names.
set(INTER_FONT_DIR ${PROJECT_SOURCE_DIR}/external/inter)
set(CODE_FONT_DIR ${PROJECT_SOURCE_DIR}/external/jetbrains-mono)
set(ICON_FONT_DIR ${PROJECT_SOURCE_DIR}/external/font-awesome)
set(ICON_FONT_HEADERS_DIR ${PROJECT_SOURCE_DIR}/external/icon-font-cpp-headers)

set(GLFW_BUILD_DOCS
    OFF
    CACHE BOOL "" FORCE)
set(GLFW_BUILD_TESTS
    OFF
    CACHE BOOL "" FORCE)
set(GLFW_BUILD_EXAMPLES
    OFF
    CACHE BOOL "" FORCE)
set(GLFW_INSTALL
    OFF
    CACHE BOOL "" FORCE)
set(JSON_BuildTests
    OFF
    CACHE BOOL "" FORCE)

# stb: image reading (gpu) and the deflate compression of sculpted volumes in scene files (core)
FetchContent_Declare(
    stb
    GIT_REPOSITORY https://github.com/nothings/stb.git
    GIT_TAG 21866938dc8288aec83f31bb02e655a0d3847cd7)

if(EMSCRIPTEN)
    # The browser build (emcmake cmake, issue #150): GLFW and WebGL 2 come with Emscripten. Scene
    # files report parse errors as exceptions; meshing needs more than the default heap and stack.
    # Background work runs on Web Workers, which needs a page served cross-origin isolated (see
    # web/). Workers are started ahead, as the page cannot wait for one to start.
    add_compile_options(-fwasm-exceptions -pthread)
    add_link_options(
        -fwasm-exceptions -pthread -sALLOW_MEMORY_GROWTH=1 -sSTACK_SIZE=8MB
        -sDEFAULT_PTHREAD_STACK_SIZE=2MB -sPTHREAD_POOL_SIZE=navigator.hardwareConcurrency+4)
    FetchContent_MakeAvailable(stb nlohmann_json glm imgui imguizmo texteditor)
    add_library(glfw INTERFACE)
    target_compile_options(glfw INTERFACE --use-port=contrib.glfw3)
    target_link_options(glfw INTERFACE --use-port=contrib.glfw3)
    add_library(OpenGL::GL INTERFACE IMPORTED)
    target_link_options(OpenGL::GL INTERFACE -sMIN_WEBGL_VERSION=2 -sMAX_WEBGL_VERSION=2
                        -sGL_ENABLE_GET_PROC_ADDRESS=1)
else()
    FetchContent_MakeAvailable(
        stb
        nlohmann_json
        glm
        glfw
        imgui
        imguizmo
        texteditor)
    find_package(OpenGL REQUIRED)
endif()

# One CMakeLists.txt per part: core (no window, no GPU), gpu (OpenGL renderer and volume sampler),
# editor (the program), cli (the headless command line tool) and tests. Third-party sources kept in
# the repository (external/): the field-aligned quad remesher and the editor fonts.
add_subdirectory(external/instant-meshes)
add_subdirectory(src/core)
add_subdirectory(src/gpu)
add_subdirectory(src/cpusdf)
# Optional modules, built when their folder is there; the editor links them when the targets exist.
# The browser cannot load compiled plugins or start the command line tool.
set(MODULES asset voxel plugins)
if(EMSCRIPTEN)
    list(REMOVE_ITEM MODULES plugins)
endif()
foreach(module ${MODULES})
    if(EXISTS ${PROJECT_SOURCE_DIR}/src/${module}/CMakeLists.txt)
        add_subdirectory(src/${module})
    endif()
endforeach()
add_subdirectory(src/editor)
if(NOT EMSCRIPTEN)
    add_subdirectory(src/cli)
    add_subdirectory(src/icons)
    if(BUILD_EXAMPLE_PLUGINS)
        add_subdirectory(plugins/examples)
    endif()
endif()
if(BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
