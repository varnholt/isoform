# Instant Meshes: field-aligned quad remeshing by Wenzel Jakob, Daniele Panozzo, Marco Tarini and
# Olga Sorkine-Hornung, "Instant Field-Aligned Meshes", SIGGRAPH Asia 2015. BSD 3-clause licence,
# see LICENSE.txt.
#
# The remeshing core of https://github.com/wjakob/instant-meshes at
# 7b3160864a2e1025af498c84cfed91cbfb613698, without the viewer, file readers, point cloud input and
# saved state, plus dset.h (zlib licence, LICENSE-dset.txt) and pcg32.h (Apache 2.0) from the same
# author. Local changes are marked "Isoform:": the progress output is silenced, a serial stand-in
# replaces Intel TBB (shim/tbb), a stable sort replaces the parallel sort, the extraction no longer
# projects onto a ray-traced copy of the input, and the solver phases and a few loops run on a
# thread pool with the same result as the serial loops (src/phaseparallel.*).

include(FetchContent)
# Eigen 3.4 (MPL 2.0, used with EIGEN_MPL2_ONLY), header only: download it without running its own
# build.
FetchContent_Declare(
    eigen
    URL https://gitlab.com/libeigen/eigen/-/archive/3.4.0/eigen-3.4.0.tar.gz
    URL_HASH SHA256=8586084f71f9bde545ee7fa6d00288b264a2b7ac3607b974e54d13e7162c1c72
    SOURCE_SUBDIR do-not-configure)
FetchContent_MakeAvailable(eigen)

add_library(
    instant_meshes STATIC
    src/adjacency.cpp
    src/cleanup.cpp
    src/dedge.cpp
    src/extract.cpp
    src/field.cpp
    src/hierarchy.cpp
    src/meshstats.cpp
    src/normal.cpp
    src/phaseparallel.cpp
    src/reorder.cpp
    src/subdivide.cpp)
target_include_directories(instant_meshes SYSTEM PUBLIC src ${eigen_SOURCE_DIR})
target_include_directories(instant_meshes SYSTEM PUBLIC shim)
target_compile_definitions(instant_meshes PUBLIC EIGEN_MPL2_ONLY)
target_compile_features(instant_meshes PRIVATE cxx_std_17)
set_target_properties(instant_meshes PROPERTIES FOLDER external)
if(MSVC)
    target_compile_definitions(
        instant_meshes
        PUBLIC _USE_MATH_DEFINES
        PRIVATE _CRT_SECURE_NO_WARNINGS)
    target_compile_options(instant_meshes PRIVATE /W0 /bigobj)
else()
    target_compile_options(instant_meshes PRIVATE -w)
endif()
