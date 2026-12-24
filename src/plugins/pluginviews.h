#ifndef PLUGINVIEWS_H
#define PLUGINVIEWS_H

// What a plugin sees of the program: the opaque handles of isoform_plugin.h, defined here.
#include <string>
#include <vector>

#include "plugins/isoform_plugin.h"

class Scene;
struct Mesh;
struct SceneObject;

/// \brief the scene a command or panel reads: every object below the root, depth first.
struct IsoformScene
{
   std::vector<const SceneObject*> objects;
   int selected_count = 0;
};

/// \brief one export: where it goes, what it writes, and why it failed.
struct IsoformExportJob
{
   std::string path;  //!< UTF-8
   const Mesh* mesh = nullptr;
   std::string error;
};

/// \brief makes the view of a scene a plugin reads.
IsoformScene makePluginScene(const Scene& scene, int selected_count);

/// \brief fills the scene and export accessors of the host table.
void fillViewFunctions(IsoformHostApi& api);

#endif  // PLUGINVIEWS_H
