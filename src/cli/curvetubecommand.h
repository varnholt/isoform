#ifndef CURVETUBECOMMAND_H
#define CURVETUBECOMMAND_H

#include <string>

#include "core/curvetube.h"
#include "core/nodelibrary.h"

/// \brief what `isoform_cli curve-tube` was given.
struct CurveTubeRequest
{
   std::string scene;   //!< scene to add to; empty starts from an empty scene
   std::string out;     //!< scene file to write
   std::string stroke;  //!< "x,y,z;x,y,z;..." world points of the tube's middle line
   curvetube::Settings settings;
   bool subtract = false;  //!< carve a groove instead of adding a tube
   bool json_output = false;
};

/// \brief adds a tube along the stroke to a scene as a Skeleton shape and saves it; returns the exit code.
int runCurveTube(const CurveTubeRequest& request, const NodeLibrary& library);

#endif  // CURVETUBECOMMAND_H
