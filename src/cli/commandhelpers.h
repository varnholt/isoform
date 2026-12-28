#ifndef COMMANDHELPERS_H
#define COMMANDHELPERS_H

/// What several isoform_cli commands share: reading and checking a scene file, printing its problems.

#include "cli/arguments.h"
#include "core/nodelibrary.h"

#include <nlohmann/json.hpp>
#include <string>
#include <vector>

using json = nlohmann::json;

constexpr float percent = 100.0f;

/// a scene file read and checked: the scene, plus every problem the check, the loader and the generator found
struct LoadedScene
{
   Scene scene;
   std::vector<std::string> problems;
   bool loaded = false;
};

// More samples than this would need several gigabytes; the editor's dialog warns at the same size.
constexpr double max_samples = 512.0e6;

constexpr float min_resolution_mm = 0.05f;

constexpr float max_resolution_mm = 10.0f;

LoadedScene loadAndCheck(const std::string& path, const NodeLibrary& library);

void printProblems(const std::vector<std::string>& problems);

/// writes a scene file a command made; a file it replaces is kept first in the scene's history (see scenehistory), so
/// `isoform_cli undo` can put it back. Returns false and the reason when either fails.
bool saveToolScene(const std::string& path, const Scene& scene, const NodeLibrary& library, std::string& error);

#endif  // COMMANDHELPERS_H
