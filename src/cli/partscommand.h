#ifndef PARTSCOMMAND_H
#define PARTSCOMMAND_H

#include <string>
#include <vector>

#include "core/nodelibrary.h"

/// \brief what `isoform_cli parts` was given.
struct PartListRequest
{
   std::string search;  //!< words that must all fit; empty lists every part
   std::string group;   //!< only this group; empty for all
   bool json_output = false;
};

/// \brief what `isoform_cli add-part` was given.
struct AddPartRequest
{
   std::string scene;  //!< scene to add to; empty starts from an empty scene
   std::string out;    //!< scene file to write
   std::string type;   //!< id of the part
   std::string name;   //!< name in the scene; empty for the part's own name
   std::string position;
   std::string rotation;
   std::string from;                   //!< ropes and chains: the point they start at; with `to` instead of a position
   std::string to;                     //!< the point they reach to
   std::string on;                     //!< patterns: id of the object that gets the relief; empty makes a sample
   std::string after;                  //!< id of the object to put it after; empty puts it last
   std::vector<std::string> settings;  //!< "parameter=value", the value a number, on, off or the name of a choice
   bool json_output = false;
};

/// \brief lists the ready-made parts that fit a search; returns the exit code.
int runPartList(const PartListRequest& request, const NodeLibrary& library);

/// \brief adds a ready-made part to a scene and saves it; returns the exit code.
int runAddPart(const AddPartRequest& request, const NodeLibrary& library);

#endif  // PARTSCOMMAND_H
