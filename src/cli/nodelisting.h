#ifndef NODELISTING_H
#define NODELISTING_H

#include <nlohmann/json.hpp>
#include <string>

#include "core/nodelibrary.h"

/// \brief describes every node type of the library: id, name, kind, category and parameters with their defaults.
nlohmann::json nodeListingJson(const NodeLibrary& library);

/// \brief the same as nodeListingJson, as lines of text for people.
std::string nodeListingText(const NodeLibrary& library);

#endif  // NODELISTING_H
