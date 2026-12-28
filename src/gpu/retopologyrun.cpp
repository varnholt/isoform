#include "gpu/retopologyrun.h"
#include <algorithm>
#include <glm/glm.hpp>
#include <map>
#include <numeric>
#include <optional>
#include <set>
#include "core/quadremesh.h"
#include "core/revolvemesh.h"
#include "core/samplingregion.h"
#include "core/shadergenerator.h"
#include "core/weldpieces.h"
#include "gpu/volumesampler.h"

namespace
{
constexpr double max_samples = 8000000;
constexpr size_t smallest_piece = 24;  // runtime triangles of a box with two quads per side

/// \brief adds a sentence to the result's note, once: several pieces can run into the same limit.
void addNote(RetopologyResult& result, const std::string& sentence)
{
   if (result.note.find(sentence) != std::string::npos)
   {
      return;
   }
   result.note += (result.note.empty() ? "" : " ") + sentence;
}

/// \brief places a part's local mesh in the world, or returns nothing for a missing mesh or a flat placement.
std::optional<PolygonMesh> inWorld(const Scene& scene, const SceneObject& part, std::expected<PolygonMesh, std::string> mesh)
{
   if (!mesh)
   {
      return std::nullopt;
   }
   const auto world = scene.worldMatrix(part.id);
   const float det = glm::determinant(glm::mat3(world));
   if (det == 0)
   {
      return std::nullopt;
   }
   for (auto& position : mesh->positions)
   {
      position = glm::vec3(world * glm::vec4(position, 1));
   }
   if (det < 0)
   {
      for (auto& face : mesh->faces)
      {
         std::swap(face.corners[1], face.corners[3]);
      }
   }
   return std::move(*mesh);
}

/// \brief returns the exact quad mesh of a part built from a profile (a cylinder, a revolved or extruded
/// outline), placed in the world, or nothing for other parts.
std::optional<PolygonMesh> profileInWorld(const Scene& scene, const SceneObject& part, int segments)
{
   return inWorld(scene, part, profileMesh(part, segments));
}

double surfaceArea(const Mesh& mesh)
{
   double area = 0;
   for (size_t t = 0; t < mesh.triangleCount(); ++t)
   {
      const auto* v = mesh.indices.data() + 3 * t;
      area += 0.5 * glm::length(glm::cross(mesh.positions[v[1]] - mesh.positions[v[0]], mesh.positions[v[2]] - mesh.positions[v[0]]));
   }
   return area;
}

/// \brief a segment count that is valid for every profile part, to find out whether a part has a profile mesh.
constexpr int probe_segments = 16;

/// \brief returns the edge length of a quad when `budget` runtime triangles (two per quad) cover `area`.
float quadSize(double area, size_t budget)
{
   return static_cast<float>(std::sqrt(area / static_cast<double>(std::max<size_t>(budget / 2, 1))));
}

/// \brief returns the segment count of a profile part: `fixed` if set, otherwise as many as make its rim out of edges
/// about `quad_size` long in the world, so it looks as round as the rest of the model and a small part stays light.
int segmentsOf(const Scene& scene, const SceneObject& part, float quad_size, int fixed)
{
   if (fixed > 0)
   {
      return fixed;
   }
   const auto radius = profileRadius(part);
   const glm::mat3 world(scene.worldMatrix(part.id));
   const float scale = std::max({glm::length(world[0]), glm::length(world[1]), glm::length(world[2])});
   return segmentsForSize(radius ? *radius * scale : 0.f, quad_size);
}

/// \brief one separate piece: the child that leads it and every object to keep visible when sampling it alone.
struct Piece
{
   int lead = 0;
   std::set<int> keep;
   bool blended = false;  //!< blended unions melt into the lead
};

bool isPlainUnion(const SceneObject& object)
{
   return object.operation.type_id == "union";
}

bool isBlendedUnion(const SceneObject& object)
{
   return object.operation.type_id.starts_with("union") && !isPlainUnion(object);
}

/// \brief splits a group whose children combine in order into pieces. Each plain union starts a piece; blended
/// unions after it join it, since they melt into it. Subtractions and other cuts change everything before them,
/// so each piece keeps the cuts that follow its lead (and the cuts of the groups around it). A piece led by a plain
/// group is split the same way.
void collectPieces(const SceneObject& group, const std::vector<int>& outer_cuts, std::vector<Piece>& pieces)
{
   std::vector<const SceneObject*> children;
   for (const auto& child : group.children)
   {
      if (child.visible && hasVisibleGeometry(child))
      {
         children.push_back(&child);
      }
   }
   for (size_t i = 0; i < children.size(); ++i)
   {
      const auto& lead = *children[i];
      if ((i > 0) && !isPlainUnion(lead))
      {
         continue;
      }
      Piece piece{lead.id, {lead.id}};
      std::vector<int> cuts = outer_cuts;
      bool blended = false;
      for (size_t j = i + 1; j < children.size(); ++j)
      {
         const auto& next = *children[j];
         if (isPlainUnion(next))
         {
            // Later cuts still apply; only the unions in between belong to other pieces.
            for (size_t k = j + 1; k < children.size(); ++k)
            {
               if (!children[k]->operation.type_id.starts_with("union"))
               {
                  cuts.push_back(children[k]->id);
               }
            }
            break;
         }
         if (isBlendedUnion(next))
         {
            piece.keep.insert(next.id);
            blended = true;
         }
         else
         {
            cuts.push_back(next.id);
         }
      }
      if ((lead.kind == SceneObject::Kind::Group) && lead.modifiers.empty() && !blended)
      {
         collectPieces(lead, cuts, pieces);
         continue;
      }
      piece.keep.insert(cuts.begin(), cuts.end());
      piece.blended = blended;
      pieces.push_back(std::move(piece));
   }
}

/// \brief hides every object below `group` that is not kept and holds nothing kept; returns true if anything
/// below stays visible.
bool showOnly(SceneObject& group, const std::set<int>& keep)
{
   bool shown = false;
   for (auto& child : group.children)
   {
      if (keep.contains(child.id))
      {
         shown |= child.visible;
         continue;
      }
      child.visible = child.visible && (child.kind == SceneObject::Kind::Group) && showOnly(child, keep);
      shown |= child.visible;
   }
   return shown;
}

std::vector<Piece> findPieces(const Scene& scene, int id)
{
   const auto* root = scene.find(id);
   if (!root || (root->kind != SceneObject::Kind::Group) || !root->modifiers.empty())
   {
      return {};
   }
   Scene tree(scene);  // the parent lookup needs a scene it may change
   for (const auto* parent = tree.parentOf(id); parent; parent = tree.parentOf(parent->id))
   {
      if (!parent->modifiers.empty())
      {
         return {};
      }
   }
   std::vector<Piece> pieces;
   collectPieces(*root, {}, pieces);
   return pieces;
}

struct SampledSurface
{
   DistanceGrid grid;
   Mesh mesh;
};

/// \brief samples the object `id` with only the objects in `keep` (and the groups holding them) shown. Small
/// surfaces get finer cells, down to a quarter of `cell_size`, so a button keeps its shape. Returns nothing if
/// no surface is left.
std::expected<std::optional<SampledSurface>, std::string>
sampleShown(const Scene& scene, const NodeLibrary& library, int id, const std::set<int>& keep, float cell_size, VolumeSampler& sampler)
{
   constexpr float cells_across_piece = 48.f;
   constexpr float finest_share = 0.25f;
   Scene residual(scene);
   showOnly(*residual.find(id), keep);
   const auto code = generateObjectCode(residual, library, id);
   if (!code.errors.empty())
   {
      return std::unexpected(code.errors.front());
   }
   std::string error;
   const auto bounds = sampler.findBounds(code, surfaceSearchBox(scene), error);
   if (!bounds)
   {
      return std::nullopt;
   }
   const auto size = bounds->max - bounds->min;
   const float largest = std::max({size.x, size.y, size.z});
   const float cell = std::clamp(largest / cells_across_piece, cell_size * finest_share, cell_size);
   SampledSurface surface{gridWithinSamples(*bounds, cell, max_samples), {}};
   if (!sampler.mesh(code, surface.grid, surface.mesh, error))
   {
      return std::unexpected(error);
   }
   if (surface.mesh.indices.empty())
   {
      return std::nullopt;
   }
   return surface;
}

/// \brief returns true when the piece, sampled with only the objects in `keep` shown, encloses the same volume as
/// `cut`, the piece sampled with all its cuts: none of the other cuts reaches it.
bool sameVolume(
   const Scene& scene,
   const NodeLibrary& library,
   int id,
   const std::set<int>& keep,
   const SampledSurface& cut,
   const RetopologyOptions& options,
   VolumeSampler& sampler
)
{
   constexpr double same_volume = 0.005;
   const auto alone = sampleShown(scene, library, id, keep, options.cell_size, sampler);
   if (!alone || !*alone)
   {
      return false;
   }
   const double whole = (*alone)->mesh.volume();
   return std::abs(whole - cut.mesh.volume()) <= same_volume * std::abs(whole);
}

/// \brief returns true for a piece that is a single profile part (a button, a foot) untouched by the cuts kept
/// with it: sampled with and without its cuts, it encloses the same volume. Its exact quad mesh can replace it.
bool isUntouchedProfile(
   const Scene& scene,
   const NodeLibrary& library,
   int id,
   const Piece& piece,
   const SampledSurface& cut,
   const RetopologyOptions& options,
   VolumeSampler& sampler
)
{
   const auto* lead = scene.find(piece.lead);
   if (piece.blended || (lead->kind != SceneObject::Kind::Shape) || !profileInWorld(scene, *lead, probe_segments))
   {
      return false;
   }
   return sameVolume(scene, library, id, {piece.lead}, cut, options, sampler);
}

/// \brief returns the visible object right after `id` among its siblings below `group`, or nothing.
const SceneObject* nextSibling(const SceneObject& group, int id)
{
   for (size_t i = 0; i < group.children.size(); ++i)
   {
      const auto& child = group.children[i];
      if (child.id == id)
      {
         for (size_t j = i + 1; j < group.children.size(); ++j)
         {
            if (group.children[j].visible)
            {
               return &group.children[j];
            }
         }
         return nullptr;
      }
      if (const auto* found = nextSibling(child, id))
      {
         return found;
      }
   }
   return nullptr;
}

/// \brief the exact quad mesh of a piece that is a panel with a window cut right after it (a screen frame) and no
/// other cut reaching it, placed in the world; nothing for other pieces.
std::optional<PolygonMesh> windowedPieceMesh(
   const Scene& scene,
   const NodeLibrary& library,
   int id,
   const Piece& piece,
   const SampledSurface& cut,
   const RetopologyOptions& options,
   VolumeSampler& sampler
)
{
   const auto* lead = scene.find(piece.lead);
   const auto* window = nextSibling(*scene.find(id), piece.lead);
   if (piece.blended || !window || !piece.keep.contains(window->id))
   {
      return std::nullopt;
   }
   auto mesh = inWorld(scene, *lead, windowedProfileMesh(*lead, *window));
   if (!mesh || !sameVolume(scene, library, id, {piece.lead, window->id}, cut, options, sampler))
   {
      return std::nullopt;
   }
   return mesh;
}

/// \brief samples each piece on its own; pieces that are plain profile parts take their exact quad mesh instead.
std::expected<RetopologyJob, std::string> preparePieces(
   const Scene& scene,
   const NodeLibrary& library,
   int id,
   const std::vector<Piece>& pieces,
   const RetopologyOptions& options,
   VolumeSampler& sampler
)
{
   RetopologyJob job{
      {}, {}, {}, {options.budget, options.crease, options.passes, 0.f, true}, Pairing::FlowAligned, false, options.budget, true
   };
   job.weld = options.weld_pieces;
   job.combine_materials = options.combine_materials;
   std::vector<bool> untouched;
   std::vector<std::optional<PolygonMesh>> windowed;
   for (const auto& piece : pieces)
   {
      auto surface = sampleShown(scene, library, id, piece.keep, options.cell_size, sampler);
      if (!surface)
      {
         return std::unexpected(surface.error());
      }
      if (!*surface)
      {
         continue;  // cut away completely
      }
      untouched.push_back(isUntouchedProfile(scene, library, id, piece, **surface, options, sampler));
      windowed.push_back(untouched.back() ? std::nullopt : windowedPieceMesh(scene, library, id, piece, **surface, options, sampler));
      job.pieces.push_back({
         .id = piece.lead,
         .name = scene.find(piece.lead)->name,
         .material = options.combine_materials ? partMaterialDescription(scene, library, piece.lead) : std::string(),
         .grid = std::move((*surface)->grid),
         .source = std::move((*surface)->mesh),
      });
   }
   // Turned parts (buttons, feet, hinges, sticks) take their exact rings: what an artist would model, with a quad grid on
   // their flat ends. Other profile parts (extruded panels, a screen frame round its window) keep theirs for when the
   // remesher cannot close them, as on a plate thinner than its quads; otherwise the remesher's quads are cleaner.
   // Each part's rings have edges about as long as the quads of the whole group, so a big knob is round and a small
   // light stays a few quads. If the turned parts would take more than half of the budget, they are remeshed too.
   double area = 0;
   for (const auto& piece : job.pieces)
   {
      area += surfaceArea(piece.source);
   }
   const float quad_size = quadSize(area, options.budget);
   size_t used = 0;
   int most = 0;
   for (size_t i = 0; i < job.pieces.size(); ++i)
   {
      const auto& lead = *scene.find(job.pieces[i].id);
      const int segments = segmentsOf(scene, lead, quad_size, options.segments);
      auto exact = untouched[i] ? profileInWorld(scene, lead, segments) : std::move(windowed[i]);
      const auto& type = lead.shape.type_id;
      const bool revolved = (lead.modifiers.size() == 1) && (lead.modifiers.front().type_id == "revolve");
      const bool turned =
         revolved ||
         (lead.modifiers.empty() && ((type == "cylinder") || (type == "chamfer_cyl") || (type == "cone") || (type == "steam_deck_stick")));
      if (exact && turned && untouched[i])
      {
         used += exact->runtimeTriangles();
         job.pieces[i].exact = std::move(exact);
         most = std::max(most, segments);
      }
      else
      {
         job.pieces[i].fallback = std::move(exact);
      }
   }
   job.result.segments = most;
   if (used > options.budget / 2)
   {
      for (auto& piece : job.pieces)
      {
         if (piece.exact)
         {
            piece.fallback = std::move(piece.exact);
            piece.exact.reset();
         }
      }
      job.result.segments = 0;
   }
   if (job.pieces.empty())
   {
      return std::unexpected("No surface sampled. Try a smaller cell size.");
   }
   return job;
}

/// \brief shares the budget among the pieces by surface area, so quads are about the same size on all of them,
/// after a floor for every piece.
std::vector<size_t> shareBudget(const std::vector<double>& areas, size_t budget)
{
   const double total = std::accumulate(areas.begin(), areas.end(), 0.0);
   // Half of the budget goes to the floors, so a small object such as a D-pad keeps its shape instead of the few quads
   // its area would earn; large flat areas give up the rest. No floor goes beyond a box of four by four quads per side.
   constexpr size_t round_piece = 192;
   const size_t floor = std::clamp(budget / (2 * areas.size()), smallest_piece, round_piece);
   const auto reserved = floor * areas.size();
   const double spare = budget > reserved ? static_cast<double>(budget - reserved) : 0.0;
   std::vector<size_t> shares;
   for (const auto area : areas)
   {
      shares.push_back(floor + static_cast<size_t>(spare * area / std::max(total, 1e-9)));
   }
   return shares;
}

/// \brief joins the pieces whose material looks the same into the first of them, for fewer draw calls in a game.
/// Pieces are kept in their order; a piece without a material entry stays on its own.
void combineByMaterial(std::vector<std::pair<int, PolygonMesh>>& pieces, const std::map<int, std::string>& materials)
{
   std::map<std::string, size_t> first;
   std::vector<std::pair<int, PolygonMesh>> combined;
   for (auto& [id, mesh] : pieces)
   {
      const auto material = materials.find(id);
      if (material == materials.end())
      {
         combined.emplace_back(id, std::move(mesh));
         continue;
      }
      const auto [slot, added] = first.try_emplace(material->second, combined.size());
      if (added)
      {
         combined.emplace_back(id, std::move(mesh));
         continue;
      }
      auto& target = combined[slot->second].second;
      const auto offset = static_cast<uint32_t>(target.positions.size());
      target.positions.insert(target.positions.end(), mesh.positions.begin(), mesh.positions.end());
      for (auto face : mesh.faces)
      {
         for (auto& corner : face.corners)
         {
            corner += offset;
         }
         target.faces.push_back(face);
      }
   }
   pieces = std::move(combined);
}
}  // namespace

std::vector<std::pair<int, PolygonMesh>> RetopologyResult::parts(int id) const
{
   std::vector<std::pair<int, PolygonMesh>> result;
   if (sampledFaces > 0)
   {
      auto sampled = *mesh;
      sampled.positions.resize(sampledVertices);
      sampled.faces.resize(sampledFaces);
      result.emplace_back(id, std::move(sampled));
   }
   result.insert(result.end(), profiles.begin(), profiles.end());
   result.insert(result.end(), pieces.begin(), pieces.end());
   return result;
}

void RetopologyResult::combine(PolygonMesh sampled)
{
   sampledFaces = sampled.faces.size();
   sampledVertices = sampled.positions.size();
   std::vector<const std::pair<int, PolygonMesh>*> separate;
   for (const auto& part : profiles)
   {
      separate.push_back(&part);
   }
   for (const auto& piece : pieces)
   {
      separate.push_back(&piece);
   }
   for (const auto* separate_part : separate)
   {
      const auto& part = *separate_part;
      const auto offset = static_cast<uint32_t>(sampled.positions.size());
      const auto& local = part.second;
      sampled.positions.insert(sampled.positions.end(), local.positions.begin(), local.positions.end());
      for (auto face : local.faces)
      {
         for (auto& index : face.corners)
         {
            index += offset;
         }
         sampled.faces.push_back(face);
      }
   }
   quads = std::ranges::count_if(sampled.faces, [](const auto& f) { return f.quad(); });
   mesh = std::make_shared<PolygonMesh>(std::move(sampled));
}

std::expected<std::variant<RetopologyJob, RetopologyResult>, std::string> prepareRetopology(
   const Scene& scene,
   const NodeLibrary& library,
   int id,
   const RetopologyOptions& options,
   VolumeSampler& sampler,
   std::optional<Bounds> bounds
)
{
   if (options.separate_pieces && (options.method == RetopologyMethod::QuadRemesh))
   {
      if (const auto pieces = findPieces(scene, id); pieces.size() > 1)
      {
         auto job = preparePieces(scene, library, id, pieces, options, sampler);
         if (!job)
         {
            return std::unexpected(job.error());
         }
         return std::move(*job);
      }
   }
   const bool quad_remesh = options.method == RetopologyMethod::QuadRemesh;
   const auto pairing = quad_remesh ? Pairing::FlowAligned : Pairing::Geometric;
   RetopologyResult initial;
   const auto budget = options.budget;
   size_t reserved = 0;
   std::optional<Scene> residual;
   bool sampled = true;
   std::vector<std::pair<int, int>> profile_parts;  // the id each profile part is exported as, and the object it is built from
   if (options.method != RetopologyMethod::Fast)
   {
      // Split only hard unions. Keep Boolean cutters and deformed groups
      // together so a procedural replacement cannot fill a cut.
      auto collect = [&](auto&& self, SceneObject& part) -> bool
      {
         if (part.kind == SceneObject::Kind::Light)
         {
            return false;
         }
         const bool group = part.kind == SceneObject::Kind::Group;
         if (group && part.modifiers.empty() &&
             std::ranges::all_of(
                part.children,
                [](const auto& child)
                { return !child.visible || child.kind == SceneObject::Kind::Light || child.operation.type_id == "union"; }
             ))
         {
            bool sampled = false;
            for (auto& child : part.children)
            {
               if (child.visible)
               {
                  child.visible = self(self, child);
                  sampled |= child.visible;
               }
            }
            return sampled;
         }
         if (!group && part.kind != SceneObject::Kind::Shape)
         {
            return true;
         }
         if (!profileInWorld(scene, part, probe_segments))
         {
            return true;
         }
         profile_parts.emplace_back(group ? part.children.front().id : part.id, part.id);
         return false;
      };
      residual.emplace(scene);
      bool transformed = false;
      for (auto* parent = residual->parentOf(id); parent; parent = residual->parentOf(parent->id))
      {
         transformed |= !parent->modifiers.empty();
      }
      sampled = transformed || collect(collect, *residual->find(id));
      if (profile_parts.empty())
      {
         residual.reset();
      }
   }
   sampled |= profile_parts.empty();
   Mesh source;
   std::optional<DistanceGrid> grid;
   if (sampled)
   {
      auto code = generateObjectCode(residual ? *residual : scene, library, id);
      if (!code.errors.empty())
      {
         return std::unexpected(code.errors.front());
      }
      std::string error;
      if (!bounds)
      {
         bounds = sampler.findBounds(code, surfaceSearchBox(scene), error);
      }
      if (!bounds)
      {
         return std::unexpected(error.empty() ? "No surface found." : error);
      }
      grid = gridWithinSamples(*bounds, options.cell_size, max_samples);
      if (grid->cell_size > options.cell_size)
      {
         char sizes[96];
         std::snprintf(
            sizes, sizeof(sizes), "The selection is too big for %.2f mm cells; used %.2f mm.", options.cell_size, grid->cell_size
         );
         addNote(initial, sizes);
      }
      if (!sampler.mesh(code, *grid, source, error))
      {
         return std::unexpected(error);
      }
      if (source.indices.empty())
      {
         return std::unexpected("No surface sampled. Try a smaller cell size.");
      }
   }
   if (!profile_parts.empty())
   {
      // Each profile part's rings get edges about as long as the quads of the whole selection. Leave room for the
      // sampled surface when reducing an assembly: while the parts take more than their share, the quads grow.
      double area = sampled ? surfaceArea(source) : 0.0;
      for (const auto& [part_id, shape_id] : profile_parts)
      {
         area += surfaceArea(profileInWorld(scene, *scene.find(shape_id), probe_segments)->triangulate());
      }
      float quad_size = quadSize(area, budget);
      int fixed = options.segments;
      for (;;)
      {
         initial.profiles.clear();
         initial.segments = 0;
         reserved = 0;
         for (const auto& [part_id, shape_id] : profile_parts)
         {
            const auto& part = *scene.find(shape_id);
            const int segments = segmentsOf(scene, part, quad_size, fixed);
            auto mesh = profileInWorld(scene, part, segments);
            reserved += mesh->runtimeTriangles();
            initial.profiles.emplace_back(part_id, std::move(*mesh));
            initial.segments = std::max(initial.segments, segments);
         }
         if ((initial.segments <= 8) || (reserved <= (sampled ? budget * 2 / 5 : budget)))
         {
            break;
         }
         if (fixed > 0)
         {
            fixed -= 8;
         }
         else
         {
            quad_size *= 1.25f;
         }
      }
      // At very low budgets the fixed bevels and caps alone can exceed
      // the limit. Keep the parts separate and reduce their triangulations.
      const size_t allowance = sampled ? budget * 3 / 5 : budget;
      if (reserved > allowance)
      {
         initial.constrained = true;
         const size_t original = reserved;
         reserved = 0;
         for (auto& part : initial.profiles)
         {
            auto mesh = part.second.triangulate();
            const auto quota = std::max<size_t>(4, mesh.triangleCount() * allowance / original);
            const auto fit = reduceToBudget(mesh, quota, options.crease);
            if (!fit)
            {
               return std::unexpected(fit.error());
            }
            auto paired = pairTriangles(mesh, pairing, options.crease);
            if (!paired)
            {
               return std::unexpected(paired.error());
            }
            reserved += *fit;
            part.second = std::move(*paired);
         }
      }
      if (reserved + (sampled ? 4 : 0) > budget)
      {
         return std::unexpected("Budget too small to keep all parts closed. Increase the triangle budget.");
      }
      if (!sampled)
      {
         initial.combine({});
         return initial;
      }
   }
   const auto method = options.method;
   const bool adaptive = (method == RetopologyMethod::Adaptive) || quad_remesh;
   const RemeshSettings settings{budget - reserved, options.crease, options.passes, adaptive ? options.deviation : 0.f, quad_remesh};
   const bool cleanup = method == RetopologyMethod::ShapeAware;
   return RetopologyJob{std::move(initial), std::move(*grid), std::move(source), settings, pairing, cleanup, budget, quad_remesh};
}

namespace
{
/// \brief retopologizes one sampled surface with the job's method; notes fallbacks and budget limits in `result`.
/// A quad remesh that cannot close the surface at the target (a part thinner than its quads, for example) is tried
/// again with up to four times as many quads, as long as that stays within `ceiling` runtime triangles; a part
/// with an exact profile mesh (`fallback`) takes that instead. If no quad mesh closes, it returns the error rather
/// than a reduced triangle surface.
std::expected<PolygonMesh, std::string> retopologizeSurface(
   const RetopologyJob& job,
   const DistanceGrid& grid,
   Mesh source,
   const RemeshSettings& settings,
   size_t ceiling,
   const std::optional<PolygonMesh>& fallback,
   RetopologyResult& result,
   StopToken stop
)
{
   if (job.quad_remesh)
   {
      // Whether a thin part closes depends on the exact quad count, so the steps are small.
      // A thin part (a screen frame) can need many times its share of a low budget, up to the ceiling.
      constexpr double densest = 24, step = 1.3;
      std::string error;
      size_t last = 0;
      for (double density = 1; density <= densest; density *= step)
      {
         const auto budget = std::min(static_cast<size_t>(static_cast<double>(settings.target_triangles) * density), ceiling);
         if (budget <= last)
         {
            break;  // the ceiling allows no more quads than the last attempt
         }
         last = budget;
         auto quads = quadRemesh(source, grid, {budget, settings.feature_angle, settings.relaxation_passes}, stop);
         if (stop.stopRequested())
         {
            return std::unexpected("Cancelled");
         }
         if (quads)
         {
            return quads;
         }
         error = quads.error();
         if (fallback && (fallback->runtimeTriangles() <= ceiling))
         {
            return *fallback;  // the part's exact profile mesh beats more and smaller quads
         }
      }
      // A reduced triangle surface is no substitute for the quads asked for: say so instead of writing it.
      return std::unexpected(error + " Try another budget or cell size.");
   }
   auto reduced = remesh(grid, settings, std::move(source), stop);
   if (!reduced && !stop.stopRequested())
   {
      // Coincident sharp feature vertices can make the dual mesh unsuitable for reduction.
      result.fallback = true;
      result.source = 0;
      reduced = remesh(grid, settings, {}, stop);
   }
   if (!reduced)
   {
      return std::unexpected(reduced.error());
   }
   if (stop.stopRequested())
   {
      return std::unexpected("Cancelled");
   }
   if (job.cleanup)
   {
      // Profile groups can still contain sampled parts. Dissolve their
      // planar interiors after the legacy reduction and relaxation.
      const auto count = reduced->mesh.triangleCount();
      auto flat = remesh(grid, {count, settings.feature_angle, 0, grid.cell_size * 0.0001f, true}, std::move(reduced->mesh), stop);
      if (!flat)
      {
         return std::unexpected(flat.error());
      }
      reduced = std::move(flat);
   }
   if (reduced->mesh.triangleCount() > settings.target_triangles)
   {
      result.constrained = true;
      auto fit = reduceToBudget(reduced->mesh, settings.target_triangles, settings.feature_angle, stop);
      if (!fit)
      {
         return std::unexpected(fit.error());
      }
   }
   return pairTriangles(reduced->mesh, job.pairing, settings.feature_angle);
}
}  // namespace

std::expected<RetopologyResult, std::string> runRetopology(RetopologyJob job, StopToken stop)
{
   auto& result = job.result;
   if (!job.pieces.empty())
   {
      // Exact profile parts first, then the sampled pieces share what is left.
      std::vector<std::optional<PolygonMesh>> meshes(job.pieces.size());
      size_t remaining = job.budget;
      std::vector<size_t> order;
      std::vector<double> areas;
      for (size_t i = 0; i < job.pieces.size(); ++i)
      {
         auto& piece = job.pieces[i];
         if (piece.exact)
         {
            remaining -= std::min(remaining, piece.exact->runtimeTriangles());
            meshes[i] = std::move(piece.exact);
            continue;
         }
         order.push_back(i);
         areas.push_back(surfaceArea(piece.source));
      }
      if (remaining < smallest_piece * order.size())
      {
         return std::unexpected(
            "Budget too small for " + std::to_string(job.pieces.size()) + " objects. Use at least " +
            std::to_string(job.budget - remaining + smallest_piece * order.size()) +
            " triangles, fewer profile segments, or one merged mesh."
         );
      }
      // Small pieces first: one that needs more quads to close takes them from the pieces still to come, and the
      // largest piece, last, takes what is left.
      auto shares = shareBudget(areas, remaining);
      std::vector<size_t> by_share(order.size());
      std::iota(by_share.begin(), by_share.end(), size_t{0});
      std::ranges::sort(by_share, {}, [&](size_t k) { return shares[k]; });
      size_t remaining_shares = std::accumulate(shares.begin(), shares.end(), size_t{0});
      for (size_t n = 0; n < by_share.size(); ++n)
      {
         const auto k = by_share[n];
         auto& piece = job.pieces[order[k]];
         result.source += piece.source.triangleCount();
         const size_t later = smallest_piece * (by_share.size() - n - 1);
         const size_t ceiling = remaining > later ? remaining - later : smallest_piece;
         auto settings = job.settings;
         settings.target_triangles = std::clamp(
            static_cast<size_t>(static_cast<double>(remaining) * shares[k] / std::max<size_t>(remaining_shares, 1)), smallest_piece, ceiling
         );
         auto mesh = retopologizeSurface(job, piece.grid, std::move(piece.source), settings, ceiling, piece.fallback, result, stop);
         if (!mesh)
         {
            // name the object, so the artist knows which one to fix or give more room
            return std::unexpected(stop.stopRequested() ? mesh.error() : piece.name + ": " + mesh.error());
         }
         remaining -= std::min(remaining, mesh->runtimeTriangles());
         remaining_shares -= shares[k];
         meshes[order[k]] = std::move(*mesh);
      }
      std::vector<WeldPiece> welded;
      for (size_t i = 0; i < job.pieces.size(); ++i)
      {
         welded.push_back({job.pieces[i].id, std::move(*meshes[i]), {&job.pieces[i].grid}});
      }
      if (job.weld)
      {
         weldPieces(welded, job.budget);
      }
      for (auto& piece : welded)
      {
         result.pieces.emplace_back(piece.id, std::move(piece.mesh));
      }
      if (job.combine_materials)
      {
         std::map<int, std::string> materials;
         for (const auto& piece : job.pieces)
         {
            materials[piece.id] = piece.material;
         }
         combineByMaterial(result.pieces, materials);
      }
      result.combine({});
      return std::move(result);
   }
   result.source = job.source.triangleCount();
   auto mixed =
      retopologizeSurface(job, job.grid, std::move(job.source), job.settings, job.settings.target_triangles, std::nullopt, result, stop);
   if (!mixed)
   {
      return std::unexpected(mixed.error());
   }
   result.combine(std::move(*mixed));
   if (result.mesh->faces.size() + result.quads > job.budget)
   {
      return std::unexpected("Combined mesh exceeds triangle budget.");
   }
   return std::move(result);
}
