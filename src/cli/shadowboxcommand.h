#ifndef SHADOWBOXCOMMAND_H
#define SHADOWBOXCOMMAND_H

#include <string>

#include "core/nodelibrary.h"

/// \brief what `isoform_cli shadowbox` was given; empty silhouettes keep the default ones.
struct ShadowBoxRequest
{
   std::string scene;     //!< scene to add to; empty starts from an empty scene
   std::string out;       //!< scene file to write
   std::string front;     //!< "x,z[,rounding];..." as the Front view shows it
   std::string side;      //!< "y,z[,rounding];..." in world coordinates
   std::string top;       //!< "x,y[,rounding];..." as the Top view shows it
   std::string position;  //!< "x,y,z" where the group goes; empty: the origin
   bool json_output = false;
};

/// \brief adds a ShadowBox built from the given silhouettes to a scene and saves it; returns the exit code.
int runShadowBox(const ShadowBoxRequest& request, const NodeLibrary& library);

#endif  // SHADOWBOXCOMMAND_H
