#ifndef REPEATCOMMAND_H
#define REPEATCOMMAND_H

#include <string>

#include "core/curverepeat.h"
#include "core/nodelibrary.h"

/// \brief what `isoform_cli repeat-along` was given.
struct RepeatRequest
{
   std::string scene;   //!< scene with the part and the surface the stroke runs over
   std::string out;     //!< scene file to write
   int part = 0;        //!< the object to repeat
   std::string stroke;  //!< "x,y,z;x,y,z;..." world points on the surface
   curverepeat::Settings settings;
   bool subtract = false;  //!< carve the copies out instead of adding them
   bool json_output = false;
};

/// \brief puts copies of the part along the stroke, each standing on the surface (normals measured on the GPU from
/// the scene without the part), as a new group, and saves the scene; returns the exit code.
int runRepeatAlong(const RepeatRequest& request, const NodeLibrary& library);

#endif  // REPEATCOMMAND_H
