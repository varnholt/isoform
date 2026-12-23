# GPU: OpenGL function loading, the raymarching viewport renderer and the volume sampler that turns
# a scene into a grid of distances (meshing now, voxel nodes later).
add_library(
    gpu STATIC
    boundsmeasurement.cpp
    boundsmeasurement.h
    cellsampler.cpp
    cellsampler.h
    cellsamplercache.cpp
    cellsamplercache.h
    distancebake.cpp
    distancebake.h
    frametimings.h
    image.cpp
    gl.cpp
    gl.h
    gpufence.cpp
    gpufence.h
    latestshaderbuild.cpp
    latestshaderbuild.h
    materialpreview.cpp
    materialpreview.h
    programbuild.cpp
    programbuild.h
    scenebounds.cpp
    scenebounds.h
    shaderprogram.cpp
    shaderprogram.h
    viewportrenderer.cpp
    viewportrenderer.h
    volumesampler.cpp
    volumesampler.h)
FetchContent_Declare(
    stb
    GIT_REPOSITORY https://github.com/nothings/stb.git
    GIT_TAG 21866938dc8288aec83f31bb02e655a0d3847cd7)
FetchContent_MakeAvailable(stb)
target_include_directories(gpu SYSTEM PRIVATE ${stb_SOURCE_DIR})
target_link_libraries(gpu PUBLIC core glfw OpenGL::GL)

# Asks laptops with two graphics chips for the faster one. Its source is compiled into every program
# linking it.
add_library(fast_gpu INTERFACE)
target_sources(fast_gpu INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/highperformancegpu.cpp)

# Renders a test scene to BMP files, meshes it and compiles its Shadertoy export, without the
# editor.
add_executable(
    gpu_check
    gpu_check.cpp
    checks/checkcommon.cpp
    checks/viewportchecks.cpp
    checks/meshchecks.cpp
    checks/boundschecks.cpp
    checks/materialchecks.cpp
    checks/workerchecks.cpp)
target_link_libraries(gpu_check PRIVATE gpu fast_gpu)
