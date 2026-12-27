# Asset module: turns a part's mesh into a game asset: UV unwrap, texture maps baked from the field
# (colour with sculpt paint, normal, ambient occlusion, roughness, metallic) and glTF / OBJ export.
# xatlas (MIT) cuts the surface into charts and packs them into the unit square for the general
# unwrap; Auto Unwrap (autounwrap.*) cuts charts by the shapes' parts and packs them with its own
# packer (uvpack.*).
FetchContent_Declare(
    xatlas
    GIT_REPOSITORY https://github.com/jpcy/xatlas.git
    # pinned, so a change upstream cannot change the build
    GIT_TAG f700c7790aaa030e794b52ba7791a05c085faf0c
    # only the source file is used; its own CMake project builds the viewer and tools
    SOURCE_SUBDIR no_cmake_project)
FetchContent_MakeAvailable(xatlas)

add_library(xatlas_lib STATIC ${xatlas_SOURCE_DIR}/source/xatlas/xatlas.cpp)
target_include_directories(xatlas_lib SYSTEM PUBLIC ${xatlas_SOURCE_DIR}/source/xatlas)
if(EMSCRIPTEN)
    # the browser build has no threads
    target_compile_definitions(xatlas_lib PRIVATE XA_MULTITHREADED=0)
endif()

add_library(
    asset STATIC
    assetexport.cpp
    assetexport.h
    assetwriter.cpp
    assetwriter.h
    autounwrap.cpp
    autounwrap.h
    mapbake.cpp
    mapbake.h
    pngencode.cpp
    uvlayoutimage.cpp
    uvlayoutimage.h
    uvobjwriter.cpp
    uvobjwriter.h
    uvpack.cpp
    uvpack.h
    uvrelax.cpp
    uvrelax.h
    uvunwrap.cpp
    uvunwrap.h)
target_include_directories(asset PUBLIC ${PROJECT_SOURCE_DIR}/src)
# Auto Unwrap relaxes charts with Eigen's sparse solver (the source instant-meshes already fetches)
FetchContent_GetProperties(eigen)
target_include_directories(asset SYSTEM PRIVATE ${stb_SOURCE_DIR} ${eigen_SOURCE_DIR})
target_link_libraries(
    asset
    PUBLIC core gpu
    PRIVATE xatlas_lib)
