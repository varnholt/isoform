#ifndef PARTSEARCH_H
#define PARTSEARCH_H

#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "core/nodelibrary.h"

/// Finds ready-made parts: library primitives and patterns with a @tags line. The Parts panel, the command line and the agent
/// tools share this search.
namespace partsearch
{
/// \brief a part that fits a search.
struct Match
{
   const NodeType* part = nullptr;
   std::map<std::string, float> preset;  //!< parameter values the search asked for: "m8" gives {size: 6}
};

/// \brief returns the groups that hold parts, in the order of the library.
std::vector<std::string> groups(const NodeLibrary& library);

/// \brief returns the parts that fit every word of the search, best match first.
///
/// A word fits when a word of the part's name, tags or group starts with it, or when it names a choice of one of the
/// part's parameters (a size such as M6). Upper and lower case are the same. An empty search returns every part.
/// \param group only parts of this group; empty for all
/// \param own parts that are not in the library, see UserParts::cards; among equals they come first
std::vector<Match>
find(const NodeLibrary& library, std::string_view search, std::string_view group = {}, std::vector<const NodeType*> own = {});
}  // namespace partsearch

#endif  // PARTSEARCH_H
