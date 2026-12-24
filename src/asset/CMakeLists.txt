# Asset module: turns a part's mesh into a game asset (UV unwrap now; texture baking and glTF export
# follow). xatlas (MIT) cuts the surface into charts and packs them into the unit square.
FetchContent_Declare(
    xatlas
    GIT_REPOSITORY https://github.com/jpcy/xatlas.git
    GIT_TAG master
    GIT_SHALLOW TRUE
    # only the source file is used; its own CMake project builds the viewer and tools
    SOURCE_SUBDIR no_cmake_project)
FetchContent_MakeAvailable(xatlas)

add_library(xatlas_lib STATIC ${xatlas_SOURCE_DIR}/source/xatlas/xatlas.cpp)
target_include_directories(xatlas_lib SYSTEM PUBLIC ${xatlas_SOURCE_DIR}/source/xatlas)

add_library(asset STATIC uvobjwriter.cpp uvobjwriter.h uvunwrap.cpp uvunwrap.h)
target_include_directories(asset PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(
    asset
    PUBLIC core
    PRIVATE xatlas_lib)
