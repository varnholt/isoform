#pragma once
#include <expected>
#include <memory>
#include <optional>
#include <string>
#include <variant>
#include "core/bounds.h"
#include "core/remesh.h"
#include "core/retopology.h"
#include "core/scene.h"
#include "core/stopflag.h"

class NodeLibrary;
class VolumeSampler;

/// \brief how the Retopology panel rebuilds a surface. The first three reduce the sampled triangles; quad remesh
/// rebuilds it as field-aligned quads (the default).
enum class RetopologyMethod
{
   Fast,
   ShapeAware,
   Adaptive,
   QuadRemesh
};

/// \brief the settings of the Retopology panel.
struct RetopologyOptions
{
   RetopologyMethod method = RetopologyMethod::QuadRemesh;
   int segments = 0;  //!< segments around each round profile part; 0 picks them from its size and the quad size
   float deviation = 0.25f;
   float cell_size = 0.5f;
   /// \brief runtime triangles the export aims for, shared by its objects. 0 with one mesh per object (quad remesh):
   /// each object gets as many quads as `tolerance` asks for; for one merged mesh and the other methods: 8000.
   size_t budget = 8000;
   float tolerance = 1.0f;  //!< one mesh per object: how far its quads may stray from its surface, in % of its size
   float crease = 40.f;
   int passes = 2;
   bool separate_pieces = true;     //!< quad remesh only: one mesh per object of a group; false: one merged skin
   bool weld_pieces = false;        //!< with separate pieces: join overlapping pieces into one mesh along their seams
   bool combine_materials = false;  //!< with separate pieces: join the objects that share a material into one mesh
   bool seams = false;              //!< quad remesh only: lay quads out from the hard edges where that comes out better
   bool recipe = false;             //!< with a budget: build each piece from its shapes' exact meshes where the scene allows it
};

/// \brief a retopologized group: the sampled surface followed by the procedural profile parts.
struct RetopologyResult
{
   std::shared_ptr<const PolygonMesh> mesh;
   size_t source = 0, quads = 0;
   std::vector<std::pair<int, PolygonMesh>> profiles;
   std::vector<std::pair<int, PolygonMesh>> pieces;  //!< separate pieces, each retopologized on its own
   size_t sampledFaces = 0, sampledVertices = 0;
   bool fallback = false;
   bool constrained = false;
   int segments = 0;
   std::string note;         //!< why the result differs from what the method promises, empty if it does not
   double recipe_share = 0;  //!< with the recipe switch: the share of the sampled surface area built from recipes
   std::vector<std::pair<std::string, std::string>> recipe_fallbacks;  //!< object name and why it kept the sampled path
   size_t seam_pieces = 0;  //!< with the seams switch: how many surfaces were laid out from their hard edges
   std::vector<std::pair<std::string, std::string>> seam_fallbacks;  //!< object name and why it was remeshed instead
   void combine(PolygonMesh sampled);

   /// \brief returns the parts for an export: the sampled surface (if any) as the retopologized object `id`, then the
   /// profile parts, then the separate pieces.
   std::vector<std::pair<int, PolygonMesh>> parts(int id) const;
};

/// \brief one separate piece of a group, sampled on its own: the object that leads it and its surface.
struct SampledPiece
{
   int id = 0;
   std::string name;      //!< the leading object's name, for messages
   std::string material;  //!< with combine_materials: what the piece's material looks like; equal ones become one mesh
   DistanceGrid grid;
   Mesh source;
   std::optional<PolygonMesh> exact;     //!< the exact quads of a plain turned part, used instead of the surface
   std::optional<PolygonMesh> fallback;  //!< the exact quads of another profile part, if remeshing fails
   float tolerance = 0;                  //!< with an adaptive count: how far its quads may stray from its surface, in mm
   double plate = 0;                     //!< a thin plate's thickness in mm (a window, a splitter), else 0
   std::vector<glm::mat4> copies;        //!< where copies of the finished mesh go (sampled once); none: as sampled
};

/// \brief the sampled part of a retopology, ready to reduce on any thread.
struct RetopologyJob
{
   RetopologyResult result;
   DistanceGrid grid;
   Mesh source;
   RemeshSettings settings;
   Pairing pairing;
   bool cleanup;
   size_t budget;
   bool quad_remesh = false;          //!< rebuild the surface as field-aligned quads instead of reducing it
   std::vector<SampledPiece> pieces;  //!< with separate pieces: these instead of `source`
   bool seams = false;                //!< take the layout from the hard edges where it is better than the remesher's quads
   bool weld = false;                 //!< join overlapping pieces along their seams
   bool combine_materials = false;    //!< join pieces with the same material into one mesh
   bool adaptive = false;             //!< each piece gets the quads its tolerance asks for (no budget); else the pieces share `budget`
};

/// \brief returns the budget the triangle methods and one merged mesh aim for: the set one, or 8000.
size_t targetBudget(const RetopologyOptions& options);

/// \brief replaces profile parts and samples the rest of the object. Needs the sampler's GL context.
/// Returns a finished result if nothing is left to sample. Pass known bounds to skip measuring them.
std::expected<std::variant<RetopologyJob, RetopologyResult>, std::string> prepareRetopology(
   const Scene& scene,
   const NodeLibrary& library,
   int id,
   const RetopologyOptions& options,
   VolumeSampler& sampler,
   std::optional<Bounds> bounds = {}
);

/// \brief reduces the sampled surface, pairs it into quads and adds the profile parts.
std::expected<RetopologyResult, std::string> runRetopology(RetopologyJob job, StopToken stop = {});
