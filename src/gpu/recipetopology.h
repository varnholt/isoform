#pragma once
#include <functional>
#include <glm/glm.hpp>
#include <optional>
#include <string>
#include <vector>
#include "core/gridsurface.h"
#include "core/retopology.h"
#include "core/solidfield.h"

class NodeLibrary;
class Scene;
struct SceneObject;

/// \brief one shape sampled on its own: its distance grid and the volume its sampled surface encloses.
struct ShapeSample
{
   DistanceGrid grid;
   double volume = 0;
   std::vector<glm::vec3> surface;  //!< corners of the sampled surface
};

/// \brief where the recipe gets what only the caller can make: a shape sampled alone (on the GPU) and a shape's exact
/// quad mesh placed in the world. Either returns nothing when it cannot.
struct RecipeSources
{
   std::function<std::optional<ShapeSample>(int id)> sample_alone;
   std::function<std::optional<PolygonMesh>(const SceneObject& shape, int segments)>
      exact_in_world;  //!< 0 segments: as many as the quad size asks for
   std::function<std::optional<ShapeSample>(int id)>
      sample_once;  //!< the shape sampled alone with its own copies (arrays, mirror) switched off
   /// \brief where the shape's own copy modifiers place whole copies of it, given the world corners of one copy: world
   /// placements, one per copy; nothing when a copy would be clipped or the copies cannot be placed.
   std::function<std::optional<std::vector<glm::mat4>>(const SceneObject& shape, const std::vector<glm::vec3>& positions)> copies;
   /// \brief the shape's exact signed distance in the world (`once`: with its own copies switched off), evaluated on
   /// the CPU; empty when the CPU code cannot evaluate it. Joins read it instead of the sampled grid, so a cut that
   /// leaves a floor thinner than a cell still closes.
   std::function<std::function<float(glm::vec3)>(const SceneObject& shape, bool once)> exact_distance;
};

/// \brief true for a modifier that places copies of its object (mirror, radial symmetry, arrays).
bool placesCopies(const std::string& type_id);

/// \brief builds a piece's quad mesh from how the scene makes it instead of remeshing its sampled surface. Every shape
/// in `ordered` (scene order; groups stand for their visible children) gets its exact quad mesh with rings about
/// `quad` long and its faces split to about `split` long edges (0 leaves them whole); the shapes are then combined one
/// after the other as the scene combines them: united, taken out or intersected, each join welded along the line where
/// the two surfaces cross.
///
/// Returns nothing, with the reason in `why`, when any step is beyond it: a shape without an exact mesh, a modifier
/// other than one extrude or revolve, a blend wider than half a quad, or a join that does not close.
std::optional<PolygonMesh> recipeMesh(
   const Scene& scene,
   const NodeLibrary& library,
   const std::vector<int>& ordered,
   float quad,
   float split,
   const RecipeSources& sources,
   std::string& why
);

/// \brief says how a mesh differs from the solid sampled in `field` (cells of `cell` mm, enclosing `sampled_volume`),
/// or nothing when it is that solid: its corners lie on the sampled surface to the precision of the samples, and it
/// holds about the same volume. Small and thin solids may differ in volume by their area times a cell, since the
/// samples make them a little fatter or thinner.
std::optional<std::string> differs(const PolygonMesh& mesh, double sampled_volume, const SolidField& field, float cell);
