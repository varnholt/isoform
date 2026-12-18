# GPU: OpenGL function loading, the raymarching viewport renderer and the volume sampler that turns
# a scene into a grid of distances (meshing now, voxel nodes later).
add_library(
    gpu STATIC
    gl.cpp
    gl.h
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
target_link_libraries(gpu PUBLIC core glfw OpenGL::GL)

# Renders a test scene to BMP files, meshes it and compiles its Shadertoy export, without the
# editor.
add_executable(gpu_check gpu_check.cpp)
target_link_libraries(gpu_check PRIVATE gpu)
