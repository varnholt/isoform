#ifndef PRINTLAYOUT_H
#define PRINTLAYOUT_H

#include <filesystem>
#include <glm/vec2.hpp>
#include "core/marchingtetrahedra.h"
#include "core/scene.h"

namespace printing
{
struct Settings
{
   glm::vec2 bed{256.0f};
   float wall = 0.8f;
   float nozzle = 0.4f;
   float resolution = 0.5f;
   bool split = false;
};

struct Part
{
   std::string name;
   Mesh mesh;
   glm::vec3 size{0};
   glm::vec2 offset{0};
   int plate = -1;
   std::vector<std::string> warnings;
   std::string error;
};

// Each printable root operand keeps its own transform and subsequent cuts and intersections.
std::vector<Scene> sources(const Scene& scene, const NodeLibrary& library);
Part prepare(std::string name, const DistanceGrid& grid, const Settings& settings);
int arrange(std::vector<Part>& parts, glm::vec2 bed);
bool exportParts(const std::filesystem::path& directory, const std::vector<Part>& parts, std::string& error);
}  // namespace printing
#endif
