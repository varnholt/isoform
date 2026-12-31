#ifndef COMMANDS_H
#define COMMANDS_H

/// The isoform_cli commands that work on Arguments, one file each (rendercommand.cpp, exportcommand.cpp, ...).

#include "cli/arguments.h"
#include "core/nodelibrary.h"

/// \brief renders a scene's views (or a turntable) to PNG files with the viewport's renderer; returns the exit code.
int runRender(const Arguments& arguments, const NodeLibrary& library);

/// \brief meshes the visible scene and writes it as STL or a plugin's export format; returns the exit code.
int runExport(const Arguments& arguments, const NodeLibrary& library);

/// \brief reports walls that are too thin and overhangs that need support; returns the exit code.
int runPrintCheck(const Arguments& arguments, const NodeLibrary& library);

/// \brief turns a part into a sculpted volume and applies the brush strokes given on the command line; returns the exit code.
int runSculpt(const Arguments& arguments, const NodeLibrary& library);

/// \brief fits a skeleton of balls into a part and adds it to the scene; returns the exit code.
int runAutoSkeleton(const Arguments& arguments, const NodeLibrary& library);

/// \brief adds or changes a part's Surface Map modifier (how patterns lie on it); returns the exit code.
int runSurfaceMap(const Arguments& arguments, const NodeLibrary& library);
/// \brief puts an image on a part like a sticker, laid out by its surface coordinates; returns the exit code.
int runDecal(const Arguments& arguments, const NodeLibrary& library);

/// \brief adds animation keys to a scene; returns the exit code.
int runKey(const Arguments& arguments, const NodeLibrary& library);

/// \brief moves a scene's camera so an object sits on a golden ratio crossing; returns the exit code.
int runPlaceCamera(const Arguments& arguments, const NodeLibrary& library);

/// \brief lets one object of a scene turn another, or sets it free; returns the exit code.
int runDrive(const Arguments& arguments, const NodeLibrary& library);

/// \brief puts ready-made wear and dirt layers on parts; returns the exit code.
int runWear(const Arguments& arguments, const NodeLibrary& library);

/// \brief gives a scene a sky and sun, or changes them; returns the exit code.
int runSky(const Arguments& arguments, const NodeLibrary& library);

/// \brief fills a scene with water up to a level, or changes it; returns the exit code.
int runWater(const Arguments& arguments, const NodeLibrary& library);

/// \brief writes the scene as a Shadertoy image tab; returns the exit code.
int runShadertoy(const Arguments& arguments, const NodeLibrary& library);

/// \brief retopology and export-asset: rebuilds a part's surface as a clean mesh, optionally with UVs and baked textures; returns the exit
/// code.
int runRetopologyCommand(const Arguments& arguments, const NodeLibrary& library);

/// \brief sdf-obj, profile-obj and revolve-obj: writes parts as OBJ with their materials; returns the exit code.
int runPartsObj(const Arguments& arguments, const NodeLibrary& library);

/// \brief checks a node file: its header, its functions and whether its GLSL compiles in a scene; returns the exit code.
int runValidateNode(const Arguments& arguments, NodeLibrary library);

#endif  // COMMANDS_H
