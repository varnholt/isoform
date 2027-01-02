# The node library (library/), the renderer shaders (shaders/), the MatCap images
# (resources/matcaps/), the pictures on the tiles (resources/tiles/) and the assembly scenes are
# compiled into the program, so it runs without them. Users can add their own nodes from a folder at
# run time.
file(
    GLOB_RECURSE
    EMBEDDED_TEXT_FILES
    CONFIGURE_DEPENDS
    ${PROJECT_SOURCE_DIR}/library/*.glsl
    ${PROJECT_SOURCE_DIR}/shaders/*.glsl
    ${PROJECT_SOURCE_DIR}/resources/matcaps/*.png
    ${PROJECT_SOURCE_DIR}/resources/tiles/*.png)
# Scenes that hold the ready-made groups of core/assemblies.cpp.
list(APPEND EMBEDDED_TEXT_FILES ${PROJECT_SOURCE_DIR}/examples/steam_deck.isoform
     ${PROJECT_SOURCE_DIR}/resources/icons/styles.json)
set(EMBEDDED_TEXT_SOURCE ${PROJECT_BINARY_DIR}/embedded/embedded_text_files.cpp)
add_custom_command(
    OUTPUT ${EMBEDDED_TEXT_SOURCE}
    COMMAND ${CMAKE_COMMAND} -DROOT=${PROJECT_SOURCE_DIR} -DOUTPUT=${EMBEDDED_TEXT_SOURCE}
            "-DFILES=${EMBEDDED_TEXT_FILES}" -P ${PROJECT_SOURCE_DIR}/cmake/embed_text_files.cmake
    DEPENDS ${EMBEDDED_TEXT_FILES} ${PROJECT_SOURCE_DIR}/cmake/embed_text_files.cmake
    COMMENT "Embedding node library and shaders"
    VERBATIM)

# The font of Text profiles: Inter Bold (SIL OFL 1.1), as the bytes of the array textFont.
set(TEXT_FONT_SOURCE ${PROJECT_BINARY_DIR}/embedded/textFont.cpp)
add_custom_command(
    OUTPUT ${TEXT_FONT_SOURCE}
    COMMAND ${CMAKE_COMMAND} -DINPUT=${INTER_FONT_DIR}/Inter-Bold.ttf -DOUTPUT=${TEXT_FONT_SOURCE}
            -DSYMBOL=textFont -P ${PROJECT_SOURCE_DIR}/cmake/embed_file.cmake
    DEPENDS ${INTER_FONT_DIR}/Inter-Bold.ttf ${PROJECT_SOURCE_DIR}/cmake/embed_file.cmake
    COMMENT "Embedding the text font")

# Core: scene, node library, shader generation, meshing and exporters. No window or GPU, so tests
# and command line tools can use it.
add_library(
    core STATIC
    ${EMBEDDED_TEXT_SOURCE}
    ${TEXT_FONT_SOURCE}
    animation.cpp
    assemblies.cpp
    assemblies.h
    cameraguides.cpp
    cameraguides.h
    camerashot.cpp
    camerashot.h
    sky.cpp
    wear.cpp
    workpieces.cpp
    workpieces.h
    sky.h
    water.cpp
    water.h
    colortext.cpp
    colortext.h
    animation.h
    autoskeleton.cpp
    autoskeleton.h
    backgroundjob.h
    bmpwriter.cpp
    bmpwriter.h
    bakedpicture.cpp
    bakedpicture.h
    boundsrefinement.cpp
    boundsrefinement.h
    creationsteps.cpp
    creationsteps.h
    curverepeat.cpp
    curverepeat.h
    curvetube.cpp
    curvetube.h
    distancetransform.cpp
    distancetransform.h
    dualcontouring.cpp
    dualcontouring.h
    embeddedfiles.cpp
    embeddedfiles.h
    escapement.cpp
    escapement.h
    matcaps.cpp
    matcaps.h
    marchingtetrahedra.cpp
    marchingtetrahedra.h
    mesh.cpp
    printmesh.cpp
    printmesh.h
    filepaths.cpp
    filepaths.h
    meshmetrics.h
    extrudemesh.cpp
    fastenermesh.cpp
    fastenermesh.h
    machinemesh.cpp
    machinemesh.h
    sheetmesh.cpp
    sheetmesh.h
    structuremesh.cpp
    structuremesh.h
    sectionmesh.cpp
    sectionmesh.h
    roundedbox.cpp
    roundedbox.h
    beammesh.cpp
    beammesh.h
    pipemesh.cpp
    pipemesh.h
    drawnplate.cpp
    drawnplate.h
    flatfill.cpp
    flatfill.h
    panelmesh.cpp
    panelmesh.h
    partbodies.cpp
    partbodies.h
    electricsmesh.cpp
    electricsmesh.h
    coolingmesh.cpp
    coolingmesh.h
    ropemesh.cpp
    ropemesh.h
    partvalues.h
    metricsizes.cpp
    metricsizes.h
    partbuilder.cpp
    partbuilder.h
    cutterfit.cpp
    cutterfit.h
    lightplacement.cpp
    lightplacement.h
    linepart.cpp
    linepart.h
    scenechange.cpp
    scenechange.h
    mainvalues.cpp
    mainvalues.h
    partobject.cpp
    partobject.h
    partsearch.cpp
    partsearch.h
    tilesubject.cpp
    tilesubject.h
    textmatch.cpp
    textmatch.h
    extrudemesh.h
    primitivemesh.cpp
    primitivemesh.h
    revolvemesh.cpp
    revolvemesh.h
    surfacenets.cpp
    textoutline.cpp
    textoutline.h
    surfacenets.h
    geartrain.cpp
    geartrain.h
    gridsurface.cpp
    gridsurface.h
    remesh.cpp
    remesh.h
    quadband.cpp
    quadband.h
    retopology.cpp
    retopology.h
    supportloops.cpp
    supportloops.h
    regularize.cpp
    regularize.h
    crossfield.cpp
    crossfield.h
    fieldremesh.cpp
    fieldremesh.h
    plateremesh.cpp
    plateremesh.h
    thinparts.cpp
    thinparts.h
    turnedbody.cpp
    turnedbody.h
    quadremesh.cpp
    quadremesh.h
    deformmesh.cpp
    deformmesh.h
    refinemesh.cpp
    refinemesh.h
    solidfield.cpp
    solidfield.h
    weldpieces.cpp
    weldpieces.h
    mesh.h
    nodeedit.cpp
    nodeedit.h
    nodefile.cpp
    nodefile.h
    nodelibrary.cpp
    nodelibrary.h
    nodetype.cpp
    numbertext.cpp
    nodetype.h
    outlinecurve.cpp
    outlinecurve.h
    outlinetangents.cpp
    outlinetangents.h
    surfaceframe.cpp
    surfaceframe.h
    parallelfor.h
    stopflag.h
    parameter.cpp
    parameter.h
    printcheck.cpp
    printcheck.h
    printlayout.cpp
    printlayout.h
    samplingregion.cpp
    samplingregion.h
    heightgrid.cpp
    scatter.cpp
    scatter.h
    scene.cpp
    shadowbox.cpp
    shadowbox.h
    skeleton.cpp
    skeleton.h
    skeletonsurface.cpp
    skeletonsurface.h
    sparsegrid.h
    scene.h
    sculpt.cpp
    sculpt.h
    sculptlayers.cpp
    sculptlayers.h
    sculptmask.cpp
    sculptmask.h
    sculptpaint.cpp
    sculptpaint.h
    scenecheck.cpp
    scenehistory.cpp
    scenehistory.h
    scenecheck.h
    scenejson.cpp
    scenejson.h
    scenecodeanimation.cpp
    scenecodebuilder.cpp
    scenecodebuilder.h
    scenecodeculling.cpp
    scenecodegroups.cpp
    scenecodelights.cpp
    scenecodelists.cpp
    similarcode.cpp
    similarcode.h
    iconpicture.cpp
    iconpicture.h
    layertable.cpp
    layertable.h
    scenecodelooks.cpp
    scenepieces.cpp
    scenepieces.h
    shaderform.cpp
    shaderform.h
    shadergenerator.cpp
    shadergenerator.h
    shadertoyexport.cpp
    shadertoyexport.h
    stackrules.cpp
    stackrules.h
    stlwriter.cpp
    stlwriter.h
    surfacecheck.cpp
    surfacecheck.h
    surfacemap.cpp
    surfacemap.h
    uniquenames.cpp
    uniquenames.h
    units.cpp
    units.h
    userparts.cpp
    userparts.h
    differencecoder.cpp
    differencecoder.h
    voxelcodec.cpp
    voxelcodec.h
    voxelvolume.cpp
    voxelvolume.h)
target_include_directories(core PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_include_directories(core SYSTEM PRIVATE ${stb_SOURCE_DIR})
target_link_libraries(core PUBLIC nlohmann_json::nlohmann_json glm::glm)
target_link_libraries(core PRIVATE instant_meshes)
target_compile_definitions(core PUBLIC APP_VERSION="${PROJECT_VERSION}" GLM_ENABLE_EXPERIMENTAL)
if(MSVC)
    target_compile_options(core PUBLIC /W4 /permissive- /utf-8 /wd4100)
    target_compile_definitions(core PUBLIC _CRT_SECURE_NO_WARNINGS NOMINMAX)
else()
    target_compile_options(core PUBLIC -Wall -Wextra)
endif()
