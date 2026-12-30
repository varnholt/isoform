#ifndef PLACECOMMAND_H
#define PLACECOMMAND_H

#include <string>
#include <vector>

#include "core/nodelibrary.h"
#include "core/scatter.h"

/// \brief what `isoform_cli drop` or `isoform_cli scatter` was given.
struct PlaceRequest
{
   std::string scene;
   std::string out;             //!< scene file to write; empty: the scene itself
   std::vector<int> parts;      //!< the objects to drop or to scatter copies of
   int target = 0;              //!< scatter: the object the copies go on
   bool as_field = false;       //!< scatter: one field made by formula instead of separate copies
   scatter::Settings settings;  //!< drop only uses sink
   bool json_output = false;

   /// \brief takes an option of these commands that has a value; false when it is none of them or the value is wrong.
   bool readOption(const std::string& option, const std::string& value);
};

/// \brief lets parts drop until they touch what lies below them, and saves the scene; returns the exit code.
int runDrop(const PlaceRequest& request, const NodeLibrary& library);

/// \brief spreads copies of parts over another one as a new group, and saves the scene; returns the exit code.
int runScatter(const PlaceRequest& request, const NodeLibrary& library);

#endif  // PLACECOMMAND_H
