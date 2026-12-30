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
    gl.cpp
    gl.h
    glportable.cpp
    glportable.h
    glsl410.cpp
    glsl410.h
    glversion.cpp
    glversion.h
    gpufence.cpp
    gpufence.h
    gpureadback.cpp
    gpureadback.h
    gputimer.cpp
    gputimer.h
    groundprobe.cpp
    groundprobe.h
    image.cpp
    imagetextures.cpp
    imagetextures.h
    latestshaderbuild.cpp
    latestshaderbuild.h
    materialpreview.cpp
    materialpreview.h
    measuredboxcache.cpp
    measuredboxcache.h
    partpreview.cpp
    partpreview.h
    pathdenoiser.cpp
    pathdenoiser.h
    placement.cpp
    placement.h
    programbinarycache.cpp
    programbuild.cpp
    programbuild.h
    raycaster.cpp
    raycaster.h
    recipetopology.cpp
    recipetopology.h
    refinementmask.cpp
    refinementmask.h
    rendercost.cpp
    rendercost.h
    retopologyrun.cpp
    retopologyrun.h
    scenebounds.cpp
    scenebounds.h
    sculptbake.cpp
    sculptbake.h
    shaderprogram.cpp
    shaderprogram.h
    skeletonfit.cpp
    skeletonfit.h
    storagelayout.h
    surfacesampler.cpp
    surfacesampler.h
    texturepixels.cpp
    texturepixels.h
    viewportcolors.h
    viewportrenderer.cpp
    viewportrenderer.h
    volumesampler.cpp
    volumesampler.h
    volumetextures.cpp
    volumetextures.h)
target_include_directories(gpu SYSTEM PRIVATE ${stb_SOURCE_DIR})
target_link_libraries(gpu PUBLIC core cpusdf glfw OpenGL::GL)

# Asks laptops with two graphics chips for the faster one. Its source is compiled into every program
# linking it.
add_library(fast_gpu INTERFACE)
target_sources(fast_gpu INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/highperformancegpu.cpp)

# Renders a test scene to BMP files, meshes it and compiles its Shadertoy export, without the
# editor.
add_executable(
    gpu_check
    checks/boundschecks.cpp
    checks/checkcommon.cpp
    checks/materialchecks.cpp
    checks/meshchecks.cpp
    checks/sculptchecks.cpp
    checks/viewportchecks.cpp
    checks/workerchecks.cpp
    gpu_check.cpp)
target_link_libraries(gpu_check PRIVATE gpu fast_gpu)
