#include "gpu/retopologyrun.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <functional>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <limits>
#include <map>
#include <numbers>
#include <numeric>
#include <optional>
#include <set>
#include <unordered_map>
#include "core/deformmesh.h"
#include "core/fastenermesh.h"
#include "core/gridsurface.h"
#include "core/machinemesh.h"
#include "core/parallelfor.h"
#include "core/plateremesh.h"
#include "core/quadremesh.h"
#include "core/revolvemesh.h"
#include "core/samplingregion.h"
#include "core/seamretopology.h"
#include "core/shadergenerator.h"
#include "core/thinparts.h"
#include "core/turnedbody.h"
#include "core/weldpieces.h"
#include "cpusdf/cpuscene.h"
#include "gpu/recipetopology.h"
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

/// \brief returns true for a profile part that turns about one axis (a button, a foot, a hinge, a stick).
bool isTurned(const SceneObject& lead)
{
   const auto& type = lead.shape.type_id;
   const bool revolved = (lead.modifiers.size() == 1) && (lead.modifiers.front().type_id == "revolve");
   return revolved || (lead.modifiers.empty() && ((type == "cylinder") || (type == "chamfer_cyl") || (type == "cone") ||
                                                  (type == "steam_deck_stick") || isFastener(type) || isMachinePart(type)));
}

/// \brief returns the radius of a round profile part in the world, 0 for other parts.
float worldRadius(const Scene& scene, const SceneObject& part)
{
   const auto radius = profileRadius(part);
   const glm::mat3 world(scene.worldMatrix(part.id));
   const float scale = std::max({glm::length(world[0]), glm::length(world[1]), glm::length(world[2])});
   return radius ? *radius * scale : 0.f;
}

/// \brief returns the segment count of a profile part: `fixed` if set, otherwise as many as make its rim out of edges
/// about `quad_size` long in the world, so it looks as round as the rest of the model and a small part stays light.
int segmentsOf(const Scene& scene, const SceneObject& part, float quad_size, int fixed)
{
   if (fixed > 0)
   {
      return fixed;
   }
   return segmentsForSize(worldRadius(scene, part), quad_size);
}

/// \brief returns the length of a rim edge on a circle of `radius` whose middle strays `tolerance` from the circle.
float chordFor(float radius, float tolerance)
{
   const float sag = std::min(tolerance, radius);
   return 2 * std::sqrt(std::max(2 * radius * sag - sag * sag, 0.f));
}

/// \brief returns the diagonal of a mesh's bounding box.
float meshSize(const Mesh& mesh)
{
   if (mesh.positions.empty())
   {
      return 0;
   }
   glm::vec3 low = mesh.positions.front(), high = low;
   for (const auto& p : mesh.positions)
   {
      low = glm::min(low, p);
      high = glm::max(high, p);
   }
   return glm::length(high - low);
}

/// \brief returns the size of the largest separate part of a mesh (one of a car's four tyres, one bolt of twenty):
/// the diagonal of its bounding box. Copies far apart do not make a small part big.
float copySize(const Mesh& mesh)
{
   std::vector<uint32_t> parent(mesh.positions.size());
   std::iota(parent.begin(), parent.end(), 0u);
   auto root = [&](uint32_t v)
   {
      while (parent[v] != v)
      {
         parent[v] = parent[parent[v]];
         v = parent[v];
      }
      return v;
   };
   for (size_t t = 0; t + 2 < mesh.indices.size(); t += 3)
   {
      parent[root(mesh.indices[t + 1])] = root(mesh.indices[t]);
      parent[root(mesh.indices[t + 2])] = root(mesh.indices[t]);
   }
   std::unordered_map<uint32_t, std::pair<glm::vec3, glm::vec3>> boxes;
   for (uint32_t v = 0; v < mesh.positions.size(); ++v)
   {
      const auto& p = mesh.positions[v];
      const auto [box, added] = boxes.try_emplace(root(v), p, p);
      box->second.first = glm::min(box->second.first, p);
      box->second.second = glm::max(box->second.second, p);
   }
   float largest = 0;
   for (const auto& [part, box] : boxes)
   {
      largest = std::max(largest, glm::length(box.second - box.first));
   }
   return largest;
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

/// \brief returns true for a group without modifiers or with only modifiers that place copies of its content (mirror,
/// radial symmetry, arrays): sampled with only some of its children shown, each still gets its copies, so the
/// children can be pieces of their own (a car's four tyres, rims and brakes).
bool onlyCopies(const SceneObject& group)
{
   static const std::set<std::string> copies{"mirror", "radial_symmetry", "array_grid", "array_circular"};
   return std::ranges::all_of(group.modifiers, [](const auto& modifier) { return !modifier.enabled || copies.contains(modifier.type_id); });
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
      if ((lead.kind == SceneObject::Kind::Group) && onlyCopies(lead) && !blended)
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

/// \brief returns the window cut right after a piece's lead when the lead is a panel with that window cut into it (a
/// screen frame) and no other cut reaches it; nothing for other pieces.
const SceneObject* windowOf(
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
   if (piece.blended || !window || !piece.keep.contains(window->id) || !windowedProfileMesh(*lead, *window) ||
       !sameVolume(scene, library, id, {piece.lead, window->id}, cut, options, sampler))
   {
      return nullptr;
   }
   return window;
}

/// \brief a mirror above a part: its axis in the frame of the mirrored group's parent, where it copies across.
struct MirrorCopy
{
   glm::mat4 frame;  //!< the parent's world matrix
   int axis = 0;
};

/// \brief a modifier above a part that repeats it round an axis or along a grid (radial symmetry, circular or linear
/// array): it places the copies in the space of its group.
struct RepeatCopy
{
   int group = 0;
   NodeInstance modifier;
   glm::mat4 frame;  //!< the group's world matrix
};

/// \brief the copies that the groups between a part and the retopologized group place of it, innermost first.
struct CopiesAbove
{
   std::vector<RepeatCopy> repeats;
   std::vector<MirrorCopy> mirrors;
   bool others = false;  //!< copies placed in a way a finished mesh cannot be copied with (a repeat outside a mirror)

   bool empty() const
   {
      return repeats.empty() && mirrors.empty();
   }
};

/// \brief returns the copies placed by the groups between `part` and the retopologized group `top`. A group's own
/// modifiers copy its content in their order, and its mirror (which works in its parent's space) after them.
CopiesAbove copiesAbove(const Scene& scene, int part, int top)
{
   CopiesAbove copies;
   Scene tree(scene);  // the parent lookup needs a scene it may change
   for (const auto* group = tree.parentOf(part); group && (group->id != top); group = tree.parentOf(group->id))
   {
      const auto* outer = tree.parentOf(group->id);
      std::vector<MirrorCopy> mirrors;
      for (const auto& modifier : group->modifiers)
      {
         if (!modifier.enabled)
         {
            continue;
         }
         const auto& type = modifier.type_id;
         if ((type == "mirror") && (modifier.values.size() >= 3))
         {
            for (int axis = 0; axis < 3; ++axis)
            {
               if (modifier.values[axis].x != 0)
               {
                  mirrors.push_back({outer ? scene.worldMatrix(outer->id) : glm::mat4(1), axis});
               }
            }
         }
         else if (((type == "radial_symmetry") || (type == "array_circular") || (type == "array_grid")) && (modifier.values.size() >= 2))
         {
            // a mesh copied by the mirrors can no longer be repeated by a group round them
            copies.others |= !copies.mirrors.empty();
            copies.repeats.push_back({group->id, modifier, scene.worldMatrix(group->id)});
         }
         else
         {
            copies.others = true;
         }
      }
      copies.mirrors.insert(copies.mirrors.end(), mirrors.begin(), mirrors.end());
   }
   return copies;
}

/// \brief returns the scene with the copies in the groups between `part` and `top` switched off (with `mirrors_only`
/// only the mirrors): sampled, it gives the part once.
Scene withoutCopies(const Scene& scene, int part, int top, bool mirrors_only)
{
   Scene single(scene);
   for (auto* group = single.parentOf(part); group && (group->id != top); group = single.parentOf(group->id))
   {
      for (auto& modifier : group->modifiers)
      {
         const auto& type = modifier.type_id;
         if ((type == "mirror") || (!mirrors_only && ((type == "radial_symmetry") || (type == "array_circular") || (type == "array_grid"))))
         {
            modifier.enabled = false;
         }
      }
   }
   return single;
}

/// \brief returns the matrix that reflects world positions across a mirror.
glm::mat4 across(const MirrorCopy& mirror)
{
   glm::mat4 flip(1);
   flip[mirror.axis][mirror.axis] = -1;
   return mirror.frame * flip * glm::inverse(mirror.frame);
}

/// \brief returns the positions placed by every one of the placements.
std::vector<glm::vec3> placed(const std::vector<glm::vec3>& positions, const std::vector<glm::mat4>& placements)
{
   std::vector<glm::vec3> all;
   all.reserve(positions.size() * placements.size());
   for (const auto& placement : placements)
   {
      for (const auto& p : positions)
      {
         all.push_back(glm::vec3(placement * glm::vec4(p, 1)));
      }
   }
   return all;
}

/// \brief returns true when the positions, with the copies of the mirrors before each, lie on the kept side of every
/// mirror: there a mirror copies them whole, and copying the finished mesh gives the same. `placements` gets the
/// placements of all copies, the first being the part where it is.
bool onKeptSide(std::vector<glm::vec3> positions, const std::vector<MirrorCopy>& mirrors, std::vector<glm::mat4>& placements)
{
   glm::vec3 low(std::numeric_limits<float>::max()), high(-std::numeric_limits<float>::max());
   for (const auto& p : positions)
   {
      low = glm::min(low, p);
      high = glm::max(high, p);
   }
   const float margin = 1e-3f * glm::length(high - low);
   for (const auto& mirror : mirrors)
   {
      const glm::mat4 local = glm::inverse(mirror.frame);
      if (std::ranges::any_of(positions, [&](const auto& p) { return glm::vec3(local * glm::vec4(p, 1))[mirror.axis] < -margin; }))
      {
         return false;
      }
      const auto reflect = across(mirror);
      const size_t count = positions.size();
      for (size_t c = 0; c < count; ++c)
      {
         positions.push_back(glm::vec3(reflect * glm::vec4(positions[c], 1)));
      }
      const size_t kept = placements.size();
      for (size_t c = 0; c < kept; ++c)
      {
         placements.push_back(reflect * placements[c]);
      }
   }
   return true;
}

/// \brief returns where a repeat places copies of content at world `positions` (the placements in world space, one
/// per copy); nothing when the content reaches across the edge of the sector or cell the repeat copies, where the
/// repeat would clip it. Points that `hidden` names are not checked. Content on the edge of a radial symmetry's half
/// sector (a bolt at angle 0) is taken to be mirrored onto itself and is only turned round; the caller checks that.
std::optional<std::vector<glm::mat4>> repeatPlacements(
   const RepeatCopy& repeat,
   const std::vector<glm::vec3>& positions,
   const std::function<bool(glm::vec3)>& hidden,
   float margin
)
{
   const auto& modifier = repeat.modifier;
   const glm::mat4 to_group = glm::inverse(repeat.frame);
   std::vector<glm::vec3> points;
   for (const auto& p : positions)
   {
      if (!hidden(p))
      {
         points.push_back(glm::vec3(to_group * glm::vec4(p, 1)));
      }
   }
   std::vector<glm::mat4> local;
   const auto turn = [](float angle) { return glm::rotate(glm::mat4(1), angle, glm::vec3(0, 0, 1)); };
   if (modifier.type_id == "array_grid")
   {
      const glm::vec3 counts = glm::max(glm::floor(modifier.values[0] + 0.5f), glm::vec3(1));
      const glm::vec3 spacing = modifier.values[1];
      for (const auto& q : points)
      {
         for (int axis = 0; axis < 3; ++axis)
         {
            if ((counts[axis] > 1) && (std::abs(q[axis]) > 0.5f * spacing[axis] + margin))
            {
               return std::nullopt;
            }
         }
      }
      const glm::vec3 first = 0.5f * (counts - 1.f);
      for (int i = 0; i < static_cast<int>(counts.x); ++i)
      {
         for (int j = 0; j < static_cast<int>(counts.y); ++j)
         {
            for (int k = 0; k < static_cast<int>(counts.z); ++k)
            {
               local.push_back(glm::translate(glm::mat4(1), spacing * (glm::vec3(i, j, k) - first)));
            }
         }
      }
   }
   else
   {
      const int count = std::max(static_cast<int>(std::floor(modifier.values[0].x + 0.5f)), 1);
      const float sector = 2 * std::numbers::pi_v<float> / static_cast<float>(count);
      // distance of every point from the line at `angle`, on the side the angle grows to
      const auto clear = [&](glm::vec3 shift, float angle, float sign)
      {
         return std::ranges::all_of(
            points,
            [&](glm::vec3 q)
            {
               const glm::vec2 p = glm::vec2(q + shift);
               return sign * (std::cos(angle) * p.y - std::sin(angle) * p.x) >= -margin;
            }
         );
      };
      if (modifier.type_id == "radial_symmetry")
      {
         // the content lives in the half sector from angle 0 to half a sector, the other half sector is its mirror
         // image, and the rotation turns all copies round
         const float rotation = glm::radians(modifier.values[1].x);
         glm::mat4 flip(1);
         flip[1][1] = -1;
         if (clear({}, 0, 1) && clear({}, 0.5f * sector, -1))
         {
            for (int k = 0; k < count; ++k)
            {
               local.push_back(turn(rotation + k * sector));
               local.push_back(turn(rotation + k * sector) * flip);
            }
         }
         else if ((count > 1) &&
                  ((clear({}, -0.5f * sector, 1) && clear({}, 0.5f * sector, -1)) || (clear({}, 0, 1) && clear({}, sector, -1))))
         {
            for (int k = 0; k < count; ++k)
            {
               local.push_back(turn(rotation + k * sector));
            }
         }
         else
         {
            return std::nullopt;
         }
      }
      else
      {
         // a circular array moves its content out by its radius into the sector round angle 0
         const glm::vec3 out(modifier.values[1].x, 0, 0);
         if ((count > 1) && !(clear(out, -0.5f * sector, 1) && clear(out, 0.5f * sector, -1)))
         {
            return std::nullopt;
         }
         for (int k = 0; k < count; ++k)
         {
            local.push_back(turn(k * sector) * glm::translate(glm::mat4(1), out));
         }
      }
   }
   std::vector<glm::mat4> placements;
   for (const auto& copy : local)
   {
      placements.push_back(repeat.frame * copy * to_group);
   }
   return placements;
}

/// \brief returns true when the content sampled once (`single`), placed at `placements`, gives the surface sampled
/// with the copies (`copied`) within `limit`, apart from points that `hidden` names (inside other pieces): every
/// point of the copied surface lies on a placed copy, and no placed copy stands out of the copied solid. Copies may
/// sink into each other (two spoke pairs whose ends meet), as they then stay out of sight.
bool placedAlike(
   const DistanceGrid& single,
   const Mesh& single_mesh,
   const DistanceGrid& copied,
   const Mesh& copied_mesh,
   const std::vector<glm::mat4>& placements,
   const std::function<bool(glm::vec3)>& hidden,
   float limit
)
{
   const auto near = [&](const DistanceGrid& grid, glm::vec3 p)
   {
      const auto sample = sampleGrid(grid, p);
      return sample && (std::abs(sample->value) <= limit);
   };
   for (const auto& p : placed(single_mesh.positions, placements))
   {
      const auto sample = sampleGrid(copied, p);
      if (!hidden(p) && !(sample && (sample->value <= limit)))
      {
         return false;
      }
   }
   std::vector<glm::mat4> back;
   for (const auto& placement : placements)
   {
      back.push_back(glm::inverse(placement));
   }
   return std::ranges::all_of(
      copied_mesh.positions,
      [&](glm::vec3 q)
      {
         return hidden(q) ||
                std::ranges::any_of(back, [&](const glm::mat4& to_single) { return near(single, glm::vec3(to_single * glm::vec4(q, 1))); });
      }
   );
}

/// \brief replaces a finished mesh with its copies at the placements (none: it stays as it is); mirrored ones get
/// their winding turned.
void addCopies(PolygonMesh& mesh, const std::vector<glm::mat4>& copies)
{
   if (copies.empty())
   {
      return;
   }
   const PolygonMesh once = std::move(mesh);
   mesh = {};
   const size_t corners = once.positions.size(), faces = once.faces.size();
   for (const auto& placement : copies)
   {
      const auto offset = static_cast<uint32_t>(mesh.positions.size());
      for (size_t c = 0; c < corners; ++c)
      {
         mesh.positions.push_back(glm::vec3(placement * glm::vec4(once.positions[c], 1)));
      }
      const bool mirrored = glm::determinant(glm::mat3(placement)) < 0;
      for (size_t f = 0; f < faces; ++f)
      {
         auto face = once.faces[f];
         for (auto& corner : face.corners)
         {
            corner += offset;
         }
         if (mirrored && face.quad())
         {
            std::swap(face.corners[1], face.corners[3]);
         }
         else if (mirrored)
         {
            face.corners = {face.corners[0], face.corners[2], face.corners[1], face.corners[1]};
         }
         mesh.faces.push_back(face);
      }
   }
}

/// \brief returns the surface points of all pieces with their copies, for the size of the whole model.
Mesh wholeModel(const std::vector<SampledPiece>& pieces)
{
   Mesh all;
   for (const auto& piece : pieces)
   {
      const auto copies = piece.copies.empty() ? piece.source.positions : placed(piece.source.positions, piece.copies);
      all.positions.insert(all.positions.end(), copies.begin(), copies.end());
   }
   return all;
}

/// \brief adds the objects below `group` that `keep` names to `ordered`, in the order they combine (the scene order).
void keptInOrder(const SceneObject& group, const std::set<int>& keep, std::vector<int>& ordered)
{
   for (const auto& child : group.children)
   {
      if (keep.contains(child.id))
      {
         ordered.push_back(child.id);
      }
      else if (child.kind == SceneObject::Kind::Group)
      {
         keptInOrder(child, keep, ordered);
      }
   }
}

/// \brief returns true when every point lies within `limit` of the sampled surface in `grid`.
bool nearSampledSurface(const DistanceGrid& grid, const std::vector<glm::vec3>& points, float limit)
{
   return std::ranges::all_of(
      points,
      [&](glm::vec3 point)
      {
         const auto sample = sampleGrid(grid, point);
         return sample && (std::abs(sample->value) <= limit);
      }
   );
}

struct TurnedRings
{
   PolygonMesh mesh;
   int segments = 0;
};

/// \brief The ring mesh of a piece that turns about one axis, such as a tyre with its opening and grooves cut out: its
/// objects' outlines are combined in the plane through the axis and spun round it. Cuts that do not turn about the
/// axis (tread notches) are left out of the rings. The rings are used only when they and the sampled piece stay
/// within the piece's tolerance of each other, both ways; nothing otherwise, and the piece is remeshed instead.
/// `least_rim` is the smallest amount a rim may stray from its circle, `fixed_segments` a segment count the user set.
std::optional<TurnedRings> turnedRings(
   const Scene& scene,
   const std::vector<int>& objects,
   const SampledPiece& piece,
   float share,
   float least_rim,
   int fixed_segments
)
{
   int skipped = 0;
   auto body = TurnedBody::of(scene, objects, skipped);
   if (!body || piece.source.positions.empty())
   {
      return std::nullopt;
   }
   // Holes no wider than the tolerance are filled (a game asset leaves out a brake disc's small holes); the sampled
   // walls inside them are then no longer on the body's surface and are not measured.
   body->fillHoles(piece.tolerance);
   const float limit = piece.tolerance + piece.grid.cell_size;
   const glm::mat4 to_lead = glm::inverse(body->world());
   const float scale = glm::length(glm::vec3(body->world()[0]));
   glm::vec2 low(0.f, std::numeric_limits<float>::max()), high(0.f, std::numeric_limits<float>::lowest());
   for (const auto& position : piece.source.positions)
   {
      if (body->inFilledHole(position, piece.grid.cell_size))
      {
         continue;
      }
      if (std::abs(body->distanceAt(position)) > limit)
      {
         return std::nullopt;  // a cut the rings leave out reaches deeper than the tolerance (a drilled hole)
      }
      const glm::vec3 local(to_lead * glm::vec4(position, 1.f));
      high.x = std::max(high.x, glm::length(glm::vec2(local)));
      low.y = std::min(low.y, local.z);
      high.y = std::max(high.y, local.z);
   }
   const float margin = limit / scale;
   low.y -= margin;
   high += glm::vec2(margin);
   constexpr float cells_across = 400.f;
   const auto outline = body->outline(low, high, std::max(high.x, high.y - low.y) / cells_across);
   float widest = 0;
   for (const auto* outlines : {&outline.chains, &outline.loops})
   {
      for (const auto& path : *outlines)
      {
         for (const auto& point : path)
         {
            widest = std::max(widest, point.x);
         }
      }
   }
   // A turned part shows its rings on its outline (a tyre's facets read at once), so they stray from the true circle
   // by a quarter of what its surface may: about 32 sides for a car tyre at a 1 % tolerance.
   const float radius = widest * scale;
   const float rim = std::max(share / 4 * 2 * radius, least_rim);
   int segments = (fixed_segments > 0) ? fixed_segments : segmentsForSize(radius, chordFor(radius, rim));
   // Holes drilled along the axis (bolt holes) are cut into the flat faces; the rings need a corner at each hole.
   std::vector<DrilledHole> holes;
   for (const auto& hole : body->holes())
   {
      holes.push_back({hole.centre, hole.radius, hole.low, hole.high});
   }
   if (!holes.empty())
   {
      const auto fitting = segmentsForHoles(holes, segments);
      if (!fitting || ((fixed_segments > 0) && (*fitting != fixed_segments)))
      {
         return std::nullopt;
      }
      segments = *fitting;
   }
   auto turned = revolveOutline(outline.chains, outline.loops, segments, holes);
   auto mesh = inWorld(scene, *scene.find(objects.front()), std::move(turned));
   if (!mesh)
   {
      return std::nullopt;
   }
   std::vector<glm::vec3> middles;
   for (const auto& face : mesh->faces)
   {
      glm::vec3 sum(0.f);
      for (int k = 0; k < face.cornerCount(); ++k)
      {
         sum += mesh->positions[face.corners[k]];
      }
      middles.push_back(sum / static_cast<float>(face.cornerCount()));
   }
   const bool close = nearSampledSurface(piece.grid, mesh->positions, limit) && nearSampledSurface(piece.grid, middles, limit);
   if (!close)
   {
      return std::nullopt;
   }
   return TurnedRings{std::move(*mesh), segments};
}

/// \brief returns where the copy modifiers of a shape itself place whole copies of it, given the world corners of one
/// copy: one placement per copy. Nothing when a copy would be clipped at the
/// edge of its cell or sector or at a mirror, or the shape has more than one copy modifier.
std::optional<std::vector<glm::mat4>> ownCopies(const Scene& scene, const SceneObject& shape, const std::vector<glm::vec3>& positions)
{
   std::vector<const NodeInstance*> copiers;
   for (const auto& modifier : shape.modifiers)
   {
      if (modifier.enabled && placesCopies(modifier.type_id))
      {
         copiers.push_back(&modifier);
      }
   }
   if ((copiers.size() != 1) || positions.empty())
   {
      return std::nullopt;
   }
   const auto& modifier = *copiers.front();
   glm::vec3 low(std::numeric_limits<float>::max()), high(-std::numeric_limits<float>::max());
   for (const auto& p : positions)
   {
      low = glm::min(low, p);
      high = glm::max(high, p);
   }
   const float margin = 1e-3f * glm::length(high - low);
   if (modifier.type_id == "mirror")
   {
      // a mirror works in the parent's space
      Scene tree(scene);
      const auto* parent = tree.parentOf(shape.id);
      const glm::mat4 frame = parent ? scene.worldMatrix(parent->id) : glm::mat4(1);
      std::vector<MirrorCopy> mirrors;
      for (int axis = 0; (axis < 3) && (axis < static_cast<int>(modifier.values.size())); ++axis)
      {
         if (modifier.values[axis].x != 0)
         {
            mirrors.push_back({frame, axis});
         }
      }
      std::vector<glm::mat4> placements{glm::mat4(1)};
      return onKeptSide(positions, mirrors, placements) ? std::optional(placements) : std::nullopt;
   }
   if (modifier.values.size() < 2)
   {
      return std::nullopt;
   }
   return repeatPlacements({shape.id, modifier, scene.worldMatrix(shape.id)}, positions, [](glm::vec3) { return false; }, margin);
}

/// \brief builds a piece from its recipe (see recipeMesh): each shape sampled alone for its field and checked against
/// its exact mesh. The result must lie on the piece as sampled with all its cuts (`sampled`, `grid`), or the sampled path
/// keeps the piece and `why` says why. With RECIPE_LOG set, every piece's outcome goes to stderr.
std::optional<PolygonMesh> recipePiece(
   const Scene& scene,
   const NodeLibrary& library,
   int id,
   const Piece& piece,
   const Mesh& sampled,
   const DistanceGrid& grid,
   float quad_size,
   float split,
   const RetopologyOptions& options,
   VolumeSampler& sampler,
   std::string& why
)
{
   std::vector<int> ordered;
   keptInOrder(*scene.find(id), piece.keep, ordered);
   const RecipeSources sources{
      [&](int shape) -> std::optional<ShapeSample>
      {
         auto surface = sampleShown(scene, library, id, {shape}, options.cell_size, sampler);
         if (!surface || !*surface)
         {
            return std::nullopt;
         }
         const double volume = (*surface)->mesh.volume();
         return ShapeSample{std::move((*surface)->grid), volume, std::move((*surface)->mesh.positions)};
      },
      [&](const SceneObject& shape, int segments) -> std::optional<PolygonMesh>
      {
         const int count = segments ? segments : segmentsOf(scene, shape, quad_size, options.segments);
         if (!hasDeformingModifiers(shape))
         {
            return profileInWorld(scene, shape, count);
         }
         // A stretched, tapered, twisted or bent shape: its own mesh with the modifiers' moves applied, in its space.
         auto deformed = deformedMesh(shape, 0, count, true, [&](const SceneObject& o) { return localObjectDistance(o, library); });
         return deformed ? inWorld(scene, shape, std::move(deformed->mesh)) : std::nullopt;
      },
      [&](int shape) -> std::optional<ShapeSample>
      {
         Scene single(scene);
         for (auto& modifier : single.find(shape)->modifiers)
         {
            modifier.enabled = modifier.enabled && !placesCopies(modifier.type_id);
         }
         auto surface = sampleShown(single, library, id, {shape}, options.cell_size, sampler);
         if (!surface || !*surface)
         {
            return std::nullopt;
         }
         const double volume = (*surface)->mesh.volume();
         return ShapeSample{std::move((*surface)->grid), volume, std::move((*surface)->mesh.positions)};
      },
      [&](const SceneObject& shape, const std::vector<glm::vec3>& positions) -> std::optional<std::vector<glm::mat4>>
      { return ownCopies(scene, shape, positions); },
      [&](const SceneObject& shape, bool once) -> std::function<float(glm::vec3)>
      {
         auto alone = std::make_shared<Scene>(scene);
         if (once)
         {
            for (auto& modifier : alone->find(shape.id)->modifiers)
            {
               modifier.enabled = modifier.enabled && !placesCopies(modifier.type_id);
            }
         }
         auto cpu = std::make_shared<CpuObjectSdf>(*alone, library, shape.id);
         if (!cpu->valid())
         {
            return {};
         }
         return [alone, cpu](glm::vec3 p) { return cpu->distance(p); };
      },
   };
   auto mesh = recipeMesh(scene, library, ordered, quad_size, split, sources, why);
   if (mesh)
   {
      if (const auto problem = differs(*mesh, sampled.volume(), SolidField::of(grid), grid.cell_size))
      {
         why = "the built piece's " + *problem + " of the sampled piece";
         mesh.reset();
      }
   }
   if (std::getenv("RECIPE_LOG"))
   {
      std::fprintf(
         stderr,
         "recipe %s: %s (%zu runtime triangles)\n",
         scene.find(piece.lead)->name.c_str(),
         mesh ? "built" : why.c_str(),
         mesh ? mesh->runtimeTriangles() : size_t{0}
      );
   }
   return mesh;
}

/// \brief samples each piece on its own for a model that must fit `options.budget`: the pieces share the budget by
/// area later. Turned profile parts take their exact rings, about as long as the quads of the whole group, unless
/// they would take more than half of the budget; other profile parts keep theirs for when remeshing fails.
std::expected<RetopologyJob, std::string> piecesForBudget(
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
   job.seams = options.seams;
   job.combine_materials = options.combine_materials;
   std::vector<bool> untouched;
   std::vector<const Piece*> sources;  // the piece each sampled piece came from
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
      sources.push_back(&piece);
      job.pieces.push_back({
         .id = piece.lead,
         .name = scene.find(piece.lead)->name,
         .material = options.combine_materials ? partMaterialDescription(scene, library, piece.lead) : std::string(),
         .grid = std::move((*surface)->grid),
         .source = std::move((*surface)->mesh),
      });
   }
   double area = 0;
   for (const auto& piece : job.pieces)
   {
      area += surfaceArea(piece.source);
   }
   const float quad_size = quadSize(area, options.budget);
   size_t used = 0;
   int most = 0;
   std::vector<bool> from_recipe(job.pieces.size(), false);
   double recipe_area = 0;
   if (options.recipe)
   {
      // Pieces built from their recipe have their faces split to about the quad size, but joins cut finer rows, edges
      // round up and thin plates have rows along their edges, so a piece may take more than its area's share of the
      // budget. Then its faces are split coarser until it fits (its rings and joins keep the quad size). Pieces that
      // cannot shrink (round rings of small parts, joins that cut finer) take more than their share; the others then
      // aim below theirs, down to half, so the recipe as a whole takes about its area's share and the sampled pieces
      // get theirs. A piece that no longer closes when split coarser keeps the last mesh that did.
      constexpr int most_tries = 4;
      constexpr double slack = 1.03, least_scale = 0.5;
      constexpr float coarsest_split = 3.f;  // quad sizes
      std::vector<std::optional<PolygonMesh>> built(job.pieces.size());
      std::vector<std::string> whys(job.pieces.size());
      std::vector<float> splits(job.pieces.size(), quad_size);
      std::vector<bool> settled(job.pieces.size(), false);  // failed, or cannot shrink any more
      const auto shareOf = [&](size_t i)
      { return static_cast<double>(options.budget) * surfaceArea(job.pieces[i].source) / std::max(area, 1e-9); };
      const auto trianglesOf = [&](size_t i) { return static_cast<double>(built[i]->runtimeTriangles()); };
      for (int attempt = 0; attempt < most_tries; ++attempt)
      {
         double scale = 1;
         if (attempt > 0)
         {
            double fair = 0, fixed = 0, open = 0;
            for (size_t i = 0; i < job.pieces.size(); ++i)
            {
               if (built[i])
               {
                  fair += shareOf(i);
                  if (settled[i])
                  {
                     fixed += trianglesOf(i);
                  }
                  else
                  {
                     open += shareOf(i);
                  }
               }
            }
            scale = (open > 0) ? std::clamp((fair - fixed) / open, least_scale, 1.0) : 1.0;
         }
         bool changed = false;
         for (size_t i = 0; i < job.pieces.size(); ++i)
         {
            if (settled[i])
            {
               continue;
            }
            const double target = scale * shareOf(i);
            if (built[i])
            {
               if (trianglesOf(i) <= slack * target)
               {
                  continue;  // fits
               }
               const float coarser =
                  std::min(splits[i] * static_cast<float>(std::sqrt(trianglesOf(i) / std::max(target, 1.0))), coarsest_split * quad_size);
               if (coarser <= splits[i] * 1.005f)
               {
                  settled[i] = true;
                  continue;
               }
               splits[i] = coarser;
            }
            auto& piece = job.pieces[i];
            std::string why;
            auto mesh = recipePiece(scene, library, id, *sources[i], piece.source, piece.grid, quad_size, splits[i], options, sampler, why);
            if (!mesh)
            {
               whys[i] = built[i] ? whys[i] : why;
               settled[i] = true;  // the first try failed, or the last closed mesh stays
               continue;
            }
            if (built[i] && (mesh->runtimeTriangles() >= built[i]->runtimeTriangles()))
            {
               settled[i] = true;  // coarser faces saved nothing: keep the last
               continue;
            }
            built[i] = std::move(mesh);
            changed = true;
            if (std::getenv("RECIPE_LOG"))
            {
               std::fprintf(
                  stderr,
                  "  %s: faces split to %.3f, %.0f runtime triangles, aim %.0f\n",
                  piece.name.c_str(),
                  splits[i],
                  trianglesOf(i),
                  target
               );
            }
         }
         if ((attempt > 0) && !changed)
         {
            break;
         }
      }
      for (size_t i = 0; i < job.pieces.size(); ++i)
      {
         if (built[i])
         {
            recipe_area += surfaceArea(job.pieces[i].source);
         }
      }
      for (size_t i = 0; i < job.pieces.size(); ++i)
      {
         if (built[i])
         {
            job.pieces[i].exact = std::move(built[i]);
            from_recipe[i] = true;
         }
         else
         {
            job.result.recipe_fallbacks.emplace_back(job.pieces[i].name, whys[i]);
         }
      }
   }
   for (size_t i = 0; i < job.pieces.size(); ++i)
   {
      if (from_recipe[i])
      {
         continue;
      }
      const auto& lead = *scene.find(job.pieces[i].id);
      const int segments = segmentsOf(scene, lead, quad_size, options.segments);
      auto exact = untouched[i] ? profileInWorld(scene, lead, segments) : std::nullopt;
      if (exact && isTurned(lead))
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
   job.result.recipe_share = (area > 0) ? recipe_area / area : 0;
   if (used > options.budget / 2)
   {
      for (size_t i = 0; i < job.pieces.size(); ++i)
      {
         auto& piece = job.pieces[i];
         if (piece.exact && !from_recipe[i])  // a piece built from its recipe is the piece itself, not a stand-in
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
   if (options.budget)
   {
      return piecesForBudget(scene, library, id, pieces, options, sampler);
   }
   RetopologyJob job{
      {}, {}, {}, {options.budget, options.crease, options.passes, 0.f, true}, Pairing::FlowAligned, false, options.budget, true
   };
   job.adaptive = true;
   job.weld = options.weld_pieces;
   job.seams = options.seams;
   job.combine_materials = options.combine_materials;
   std::vector<bool> untouched;
   std::vector<const SceneObject*> windows;
   std::vector<bool> other_copies;
   std::vector<std::vector<int>> members;
   // A part under mirrors or repeats (a car's four wheels from one, a rim's spokes from one) is sampled and meshed
   // once and its mesh copied: finer cells for one copy than for the box round all, and the same quads on every copy.
   struct Sampled
   {
      std::optional<SampledSurface> surface;
      CopiesAbove copies;
      enum class Variant
      {
         Whole,
         WithoutMirrors,
         WithoutCopies,
         Pair
      } scene = Variant::Whole;           //!< which copies the sampled scene had
      std::vector<glm::mat4> placements;  //!< where the copies go, the part as sampled first; none: sampled with them
      bool others = false;                //!< copies remain in the sampled surface
      bool anchored = true;               //!< the surface lies where the part shows (a circular array moves it)
      std::optional<Scene> pair;          //!< the scene that gives a part with its mirror image in a radial symmetry
   };
   const auto sceneOf = [&](const Piece& piece, Sampled::Variant variant) -> Scene
   {
      return (variant == Sampled::Variant::Whole) ? scene
                                                  : withoutCopies(scene, piece.lead, id, variant == Sampled::Variant::WithoutMirrors);
   };
   // samples a piece with its repeats; its mirrors copy the mesh when it lies on their kept side
   const auto sampleMirrored = [&](const Piece& piece, Sampled& sampled) -> std::expected<void, std::string>
   {
      const auto& mirrors = sampled.copies.mirrors;
      sampled.others = sampled.copies.others || !sampled.copies.repeats.empty();
      sampled.anchored = true;
      sampled.placements.clear();
      sampled.scene = mirrors.empty() ? Sampled::Variant::Whole : Sampled::Variant::WithoutMirrors;
      auto surface = sampleShown(sceneOf(piece, sampled.scene), library, id, piece.keep, options.cell_size, sampler);
      if (surface && *surface && !mirrors.empty())
      {
         sampled.placements = {glm::mat4(1)};
         if (!onKeptSide((*surface)->mesh.positions, mirrors, sampled.placements))
         {
            // a mirror cuts the part: sample it with its copies
            sampled.placements.clear();
            sampled.scene = Sampled::Variant::Whole;
            surface = sampleShown(scene, library, id, piece.keep, options.cell_size, sampler);
         }
      }
      if (!surface)
      {
         return std::unexpected(surface.error());
      }
      sampled.surface = std::move(*surface);
      return {};
   };
   std::vector<Sampled> sampled_all(pieces.size());
   for (size_t i = 0; i < pieces.size(); ++i)
   {
      auto& sampled = sampled_all[i];
      sampled.copies = copiesAbove(scene, pieces[i].lead, id);
      if (sampled.copies.repeats.empty() || sampled.copies.others)
      {
         if (auto done = sampleMirrored(pieces[i], sampled); !done)
         {
            return std::unexpected(done.error());
         }
         continue;
      }
      auto surface =
         sampleShown(sceneOf(pieces[i], Sampled::Variant::WithoutCopies), library, id, pieces[i].keep, options.cell_size, sampler);
      if (!surface)
      {
         return std::unexpected(surface.error());
      }
      sampled.surface = std::move(*surface);
      sampled.scene = Sampled::Variant::WithoutCopies;
      sampled.anchored = std::ranges::all_of(sampled.copies.repeats, [](const auto& r) { return r.modifier.type_id == "radial_symmetry"; });
   }
   // A repeated part is copied where the repeat would not clip it and the copies give what sampling with the repeat
   // gives. What lies inside other parts is not looked at: a spoke's end buried in the hub may cross into the next
   // sector. A part that reaches across the edge of a radial symmetry's half sector meets its mirror image there (two
   // spokes joined in a V): the part and its mirror image across the first edge are sampled as one pair and turned
   // round; where the pair reaches across the other edge it must sink into the next pair.
   for (size_t i = 0; i < pieces.size(); ++i)
   {
      auto& sampled = sampled_all[i];
      if ((sampled.scene != Sampled::Variant::WithoutCopies) || !sampled.surface)
      {
         continue;
      }
      const auto hidden = [&](glm::vec3 p)
      {
         for (size_t j = 0; j < sampled_all.size(); ++j)
         {
            if ((j != i) && sampled_all[j].anchored && sampled_all[j].surface)
            {
               const auto& grid = sampled_all[j].surface->grid;
               const auto sample = sampleGrid(grid, p);
               if (sample && (sample->value < -2 * grid.cell_size))
               {
                  return true;
               }
            }
         }
         return false;
      };
      auto copied =
         sampleShown(sceneOf(pieces[i], Sampled::Variant::WithoutMirrors), library, id, pieces[i].keep, options.cell_size, sampler);
      if (!copied)
      {
         return std::unexpected(copied.error());
      }
      // true when the surface placed at `placements` gives the copied one; the mirrors then add theirs
      const auto copiesFit = [&](const SampledSurface& once, std::vector<glm::mat4>& placements)
      {
         const float limit = 2 * std::max(once.grid.cell_size, *copied ? (*copied)->grid.cell_size : 0.f);
         return *copied && placedAlike(once.grid, once.mesh, (*copied)->grid, (*copied)->mesh, placements, hidden, limit) &&
                onKeptSide(placed(once.mesh.positions, placements), sampled.copies.mirrors, placements);
      };
      const auto& once = *sampled.surface;
      std::vector<glm::mat4> placements{glm::mat4(1)};
      bool fits = true;
      for (const auto& repeat : sampled.copies.repeats)
      {
         const auto copies = repeatPlacements(repeat, placed(once.mesh.positions, placements), hidden, 2 * once.grid.cell_size);
         if (!copies)
         {
            fits = false;
            break;
         }
         std::vector<glm::mat4> next;
         for (const auto& copy : *copies)
         {
            for (const auto& placement : placements)
            {
               next.push_back(copy * placement);
            }
         }
         placements = std::move(next);
      }
      fits = fits && copiesFit(once, placements);
      const auto& repeats = sampled.copies.repeats;
      const int folds = static_cast<int>(std::floor(repeats.front().modifier.values[0].x + 0.5f));
      if (!fits && (repeats.size() == 1) && (repeats.front().modifier.type_id == "radial_symmetry") && (folds > 1))
      {
         const auto& repeat = repeats.front();
         const float sector = 360.f / static_cast<float>(folds);
         const float rotation = repeat.modifier.values[1].x;
         // a radial symmetry of one copy without rotation mirrors the content across the line at angle 0, in place
         {
            Scene pair = sceneOf(pieces[i], Sampled::Variant::WithoutCopies);
            for (auto& modifier : pair.find(repeat.group)->modifiers)
            {
               if (modifier.type_id == "radial_symmetry")
               {
                  modifier.enabled = true;
                  modifier.values[0].x = 1;
                  modifier.values[1].x = 0;
               }
            }
            auto surface = sampleShown(pair, library, id, pieces[i].keep, options.cell_size, sampler);
            if (!surface)
            {
               return std::unexpected(surface.error());
            }
            placements.clear();
            for (int k = 0; k < folds; ++k)
            {
               placements.push_back(
                  repeat.frame * glm::rotate(glm::mat4(1), glm::radians(rotation + k * sector), glm::vec3(0, 0, 1)) *
                  glm::inverse(repeat.frame)
               );
            }
            if (*surface && copiesFit(**surface, placements))
            {
               fits = true;
               sampled.surface = std::move(*surface);
               sampled.pair = std::move(pair);
               sampled.scene = Sampled::Variant::Pair;
               sampled.others = true;  // the pair holds a mirror image: no exact mesh of the part once fits it
            }
         }
      }
      if (fits)
      {
         sampled.placements = std::move(placements);
      }
      else if (auto done = sampleMirrored(pieces[i], sampled); !done)
      {
         return std::unexpected(done.error());
      }
   }
   // the window found for a piece points into the scene it was sampled from, so those scenes stay
   std::deque<Scene> sampled_scenes;
   for (size_t i = 0; i < pieces.size(); ++i)
   {
      const auto& piece = pieces[i];
      auto& sampled_piece = sampled_all[i];
      if (!sampled_piece.surface)
      {
         continue;  // cut away completely
      }
      if (sampled_piece.pair)
      {
         sampled_scenes.push_back(std::move(*sampled_piece.pair));
      }
      else if (sampled_piece.scene != Sampled::Variant::Whole)
      {
         sampled_scenes.push_back(sceneOf(piece, sampled_piece.scene));
      }
      const Scene& sampled = (sampled_piece.pair || (sampled_piece.scene != Sampled::Variant::Whole)) ? sampled_scenes.back() : scene;
      auto& surface = *sampled_piece.surface;
      untouched.push_back(isUntouchedProfile(sampled, library, id, piece, surface, options, sampler));
      windows.push_back(untouched.back() ? nullptr : windowOf(sampled, library, id, piece, surface, options, sampler));
      other_copies.push_back(sampled_piece.others);
      keptInOrder(*scene.find(id), piece.keep, members.emplace_back());
      job.pieces.push_back({
         .id = piece.lead,
         .name = scene.find(piece.lead)->name,
         .material = options.combine_materials ? partMaterialDescription(scene, library, piece.lead) : std::string(),
         .grid = std::move(surface.grid),
         .source = std::move(surface.mesh),
         .copies = std::move(sampled_piece.placements),
      });
   }
   // Turned parts (buttons, feet, hinges, sticks) take their exact rings: what an artist would model, with a quad grid on
   // their flat ends. Other profile parts (extruded panels, a screen frame round its window) keep theirs for when the
   // remesher cannot close them, as on a plate thinner than its quads; otherwise the remesher's quads are cleaner.
   // Each part's rings have edges about as long as the quads of the whole group, so a big knob is round and a small
   // light stays a few quads. If the turned parts would take more than half of the budget, they are remeshed too.
   //
   // Each object may stray `tolerance` percent of its own size from its surface, but no less than a fifth of that
   // share of the whole model (a small button need not be exact to the hundredth of a millimetre) and no less
   // than a quarter of a sample cell, which is as exact as the sampled surface is.
   const Mesh all = wholeModel(job.pieces);
   const float share = options.tolerance / 100.f;
   const float least = std::max(share / 5 * meshSize(all), options.cell_size / 4);
   int most = 0;
   for (size_t i = 0; i < job.pieces.size(); ++i)
   {
      auto& piece = job.pieces[i];
      const float size = copySize(piece.source);
      piece.tolerance = std::max(share * size, least);
      const auto& lead = *scene.find(piece.id);
      // A round part's rim strays from the circle by no more than the tolerance of a part as wide as the rim (a long
      // hinge is as round as a button), but by at least a fifth of the model's share: its exact rings cost little.
      // A window frame gets about ten quads across.
      const float radius = worldRadius(scene, lead);
      const float rim = std::max({share * 2 * radius, share / 5 * meshSize(all), options.cell_size / 4});
      const int segments = segmentsOf(scene, lead, chordFor(radius, rim), options.segments);
      // an exact mesh is the part once: radial or array copies would be missing from it
      auto exact = other_copies[i] ? std::nullopt
                   : untouched[i]  ? profileInWorld(scene, lead, segments)
                   : windows[i]    ? inWorld(scene, lead, windowedProfileMesh(lead, *windows[i], size / 10))
                                   : std::nullopt;
      const bool turned = isTurned(lead);
      // A window frame takes its ring of quads too: the remesher cannot follow the window's corners as cleanly.
      if (exact && ((turned && untouched[i]) || windows[i]))
      {
         piece.exact = std::move(exact);
         most = std::max(most, windows[i] ? 0 : segments);
      }
      else
      {
         piece.fallback = std::move(exact);
      }
      // Parts that turn about one axis but are cut (a tyre), or are not a plain profile part (a tube), take rings too.
      if (!piece.exact && !other_copies[i] && !windows[i])
      {
         const float least_rim = options.cell_size / 4;
         if (auto rings = turnedRings(scene, members[i], piece, share, least_rim, options.segments))
         {
            piece.exact = std::move(rings->mesh);
            most = std::max(most, rings->segments);
         }
      }
   }
   job.result.segments = most;
   if (job.pieces.empty())
   {
      return std::unexpected("No surface sampled. Try a smaller cell size.");
   }
   return job;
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
   const auto budget = targetBudget(options);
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
   RetopologyJob job{std::move(initial), std::move(*grid), std::move(source), settings, pairing, cleanup, budget, quad_remesh};
   job.seams = options.seams;
   return job;
}

namespace
{
/// \brief retopologizes one sampled surface with the job's method; notes fallbacks and budget limits in `result`.
/// A quad remesh that cannot close the surface at the target (a part thinner than its quads, for example) is tried
/// again with up to four times as many quads, as long as that stays within `ceiling` runtime triangles; a part
/// with an exact profile mesh (`fallback`) takes that instead. If no quad mesh closes, it returns the error rather
/// than a reduced triangle surface.
std::expected<PolygonMesh, std::string> remeshSurface(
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
      constexpr double densest = 24, step = 1.5;
      // times the piece's share, to bring back thin parts the quads lost; more would starve the other pieces
      constexpr size_t most_for_thin = 3;
      constexpr size_t most_for_small = 384;  // a small piece may take its multiple, a wide plate has a big share already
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
         // corners settle only on meshes sized by their tolerance; a budget's quads stay as the remesher placed them
         const QuadRemeshSettings quad_settings{budget, settings.feature_angle, settings.relaxation_passes, job.adaptive};
         auto quads = quadRemesh(source, grid, quad_settings, stop);
         if (stop.stopRequested())
         {
            return std::unexpected("Cancelled");
         }
         if (quads)
         {
            // Mending stays near the piece's own share, however many more quads it took to close: a mended piece must
            // not starve the pieces after it.
            const size_t share = std::max(settings.target_triangles, quads->runtimeTriangles());
            auto mended = mendThinParts(source, grid, *quads, quad_settings, share, stop);
            const size_t more = std::max(share, std::min({ceiling, most_for_thin * settings.target_triangles, most_for_small}));
            if (mended.missing && (more > share))
            {
               mended = mendThinParts(source, grid, *quads, quad_settings, more, stop);  // a separate part is gone (one strut of two)
            }
            if (stop.stopRequested())
            {
               return std::unexpected("Cancelled");
            }
            if (mended.lost && fallback && (fallback->runtimeTriangles() <= more) && keepsForm(source, *fallback))
            {
               return *fallback;
            }
            if (mended.lost)
            {
               addNote(result, "Parts much thinner than the quads were left out or simplified; a bigger budget keeps more of them.");
            }
            if (mended.mesh.faces.empty())
            {
               return quads;
            }
            return std::move(mended.mesh);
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

/// \brief returns how far the mesh strays from the grid's surface: the distance that nine in ten of its face middles
/// and edge middles stay within. The last tenth sits on hard edges the quads round off a little; more and smaller
/// quads everywhere would barely help there, and loops along those edges are the cure.
float deviation(const PolygonMesh& mesh, const DistanceGrid& grid)
{
   std::vector<float> distances;
   auto add = [&](glm::vec3 p)
   {
      const auto sample = sampleGrid(grid, p);
      distances.push_back(sample ? std::abs(sample->value) : grid.cell_size * 4);
   };
   for (const auto& face : mesh.faces)
   {
      const size_t n = face.quad() ? 4 : 3;
      glm::vec3 middle(0.f);
      for (size_t c = 0; c < n; ++c)
      {
         const auto& a = mesh.positions[face.corners[c]];
         middle += a;
         add(0.5f * (a + mesh.positions[face.corners[(c + 1) % n]]));
      }
      add(middle / static_cast<float>(n));
   }
   if (distances.empty())
   {
      return 0;
   }
   const auto at = distances.begin() + static_cast<std::ptrdiff_t>((distances.size() - 1) * 9 / 10);
   std::nth_element(distances.begin(), at, distances.end());
   return *at;
}

/// \brief says in what way a seam layout is worse than the remesher's quads, or nothing when it can take their place.
std::string worseThanRemeshed(const PolygonMesh& layout, const PolygonMesh& remeshed, const DistanceGrid& grid)
{
   // The sampled surface itself is not more exact than a fraction of a cell.
   constexpr float cell_share = 0.05f;

   if (deviation(layout, grid) > deviation(remeshed, grid) + cell_share * grid.cell_size)
   {
      return "the layout strays further from the surface";
   }
   const auto ours = faceQuality(layout);
   const auto theirs = faceQuality(remeshed);
   if ((ours.cornerError > theirs.cornerError) || (ours.badCornerError > theirs.badCornerError))
   {
      return "the layout has worse corners";
   }
   return ours.poleShare > theirs.poleShare ? "the layout has more poles" : "";
}

/// \brief retopologizes one sampled surface like remeshSurface(). With the job's seams switch it also lays the quads out from
/// the hard edges, and takes that layout where it is better in every respect.
std::expected<PolygonMesh, std::string> retopologizeSurface(
   const RetopologyJob& job,
   const DistanceGrid& grid,
   Mesh source,
   const RemeshSettings& settings,
   size_t ceiling,
   const std::optional<PolygonMesh>& fallback,
   RetopologyResult& result,
   StopToken stop,
   const std::string& name = {}
)
{
   if (!job.seams || !job.quad_remesh)
   {
      return remeshSurface(job, grid, std::move(source), settings, ceiling, fallback, result, stop);
   }
   auto layout = seamRetopology(source, {settings.target_triangles, settings.feature_angle});
   auto remeshed = remeshSurface(job, grid, std::move(source), settings, ceiling, fallback, result, stop);
   if (stop.stopRequested())
   {
      return remeshed;
   }
   const std::string reason = !layout ? layout.error() : (remeshed ? worseThanRemeshed(*layout, *remeshed, grid) : "");
   if (!reason.empty())
   {
      result.seam_fallbacks.emplace_back(name, reason);
      return remeshed;
   }
   ++result.seam_pieces;
   return std::move(*layout);
}

/// \brief returns the largest quad size that still puts eight quads round the thin round parts of a surface (a
/// bear's arms and legs, a stick), or 0 when it has too few of them to matter. At each of up to 4000 surface points
/// it walks inward to the middle of the part; the part is round there when the surface lies about as far away
/// across as straight back (a limb), not only straight back (a plate, which needs no quads round its edge).
double thinPartQuad(const Mesh& surface, const DistanceGrid& grid)
{
   constexpr size_t points = 4000;
   constexpr double around = 8, share = 0.08;  // eight quads round limbs that make up at least 8% of the surface
   const size_t stride = std::max<size_t>(1, surface.positions.size() / points);
   std::vector<double> sizes;
   size_t seen = 0;
   for (size_t i = 0; i < surface.positions.size(); i += stride)
   {
      ++seen;
      const auto p = surface.positions[i];
      const auto at = sampleGrid(grid, p);
      if (!at || (glm::length(at->gradient) < 1e-6f))
      {
         continue;
      }
      const glm::vec3 n = glm::normalize(at->gradient);
      // walk inward while the distance grows: it peaks in the middle of the part, at the part's radius
      float radius = 0;
      for (float depth = grid.cell_size; depth < 200.f; depth += grid.cell_size)
      {
         const auto inside = sampleGrid(grid, p - n * depth);
         if (!inside || (-inside->value < radius))
         {
            break;
         }
         radius = -inside->value;
      }
      if (radius < 2 * grid.cell_size)
      {
         continue;  // thinner than the sampling resolves
      }
      const glm::vec3 middle = p - n * radius;
      const glm::vec3 side = glm::normalize(glm::cross(n, std::abs(n.x) < 0.9f ? glm::vec3(1, 0, 0) : glm::vec3(0, 1, 0)));
      const glm::vec3 other = glm::cross(n, side);
      float across = 0;  // how far inside the part a step of one radius sideways still is, at most
      for (const auto direction : {side, -side, other, -other})
      {
         const auto there = sampleGrid(grid, middle + direction * radius);
         across = std::max(across, there ? -there->value : 0.f);
      }
      if (across < 0.4f * radius)
      {
         sizes.push_back(2 * std::numbers::pi * radius / around);
      }
   }
   if (sizes.size() < static_cast<size_t>(share * static_cast<double>(seen)) || sizes.empty())
   {
      return 0;
   }
   // the thin part's typical radius decides, not its very tip
   const auto at = sizes.begin() + static_cast<std::ptrdiff_t>(sizes.size() / 4);
   std::nth_element(sizes.begin(), at, sizes.end());
   return *at;
}

/// \brief a piece's quads and the quad size they were made with.
struct SizedQuads
{
   PolygonMesh mesh;
   double quad = 0;
   bool thin = false;  //!< bigger quads did not close it or lost its surface: its size comes from being thin
   std::string note;   //!< what the piece stays off by, when it stays farther off than its tolerance
};

/// \brief remeshes a piece with quads about `quad` long; `split`: with half as many across, each face then split
/// into quads, for quads only. `crease`: the bend in degrees from which edges are followed (0: the job's).
std::expected<PolygonMesh, std::string>
quadsOfSize(const RetopologyJob& job, const SampledPiece& piece, double quad, bool split, StopToken stop, float crease = 0)
{
   const double area = surfaceArea(piece.source);
   const auto budget = std::max<size_t>(smallest_piece, static_cast<size_t>(2 * area / ((split ? 4 : 1) * quad * quad)));
   const QuadRemeshSettings settings{budget, (crease > 0) ? crease : job.settings.feature_angle, job.settings.relaxation_passes};
   // a plate thinner than its quads: quads on both faces and one row round the rim, as an artist models it
   constexpr double plate_quads = 1.5;
   auto quads = (piece.plate > 0) && (quad > plate_quads * piece.plate)
                   ? plateRemesh(piece.grid, piece.plate, (split ? 2 : 1) * quad, settings, stop)
                   : quadRemesh(piece.source, piece.grid, settings, stop);
   if (!quads || !split)
   {
      return quads;
   }
   return splitIntoQuads(*quads, piece.grid);
}

/// \brief returns the piece's quads at `quad` size remeshed once more with gentler bends followed as edges, when that
/// mesh stays at least as close to the surface with hardly more faces or triangles: a car's shoulder line is soft
/// at the size of its samples but sharp at the size of its quads, and rows along it keep the side from going wavy.
/// Pieces with small rounded edges (a Game Boy case) get more faces that way and keep their mesh.
PolygonMesh
followGentlerEdges(const RetopologyJob& job, const SampledPiece& piece, PolygonMesh direct, double quad, StopToken stop, float& crease)
{
   constexpr float gentler = 20.f;
   constexpr double kept_area = 0.9;
   if ((piece.plate > 0) || (job.settings.feature_angle <= gentler))
   {
      return direct;
   }
   auto soft = quadsOfSize(job, piece, quad, false, stop, gentler);
   if (!soft || (surfaceArea(soft->triangulate()) < kept_area * surfaceArea(direct.triangulate())))
   {
      return direct;
   }
   const auto triangles = [](const PolygonMesh& mesh)
   { return std::ranges::count_if(mesh.faces, [](const auto& face) { return !face.quad(); }); };
   const float before = deviation(direct, piece.grid), after = deviation(*soft, piece.grid);
   // a few faces or triangles more are worth straight rows
   const auto faces = static_cast<double>(direct.faces.size());
   const bool lean = (static_cast<double>(soft->faces.size()) <= 1.02 * faces) &&
                     (static_cast<double>(triangles(*soft)) <= static_cast<double>(triangles(direct)) + 0.002 * faces);
   if ((after <= before) && lean)
   {
      crease = gentler;
      return std::move(*soft);
   }
   return direct;
}

/// \brief returns the piece's quads at `quad` size with no triangles left, where the remesher left many: on rounded
/// forms it scatters triangles among its quads, and a mesh made of quads only from half as many quads across, each
/// split into four, follows the form as well when it keeps as close to the surface. A hard-surface piece with only
/// a few triangles keeps its direct quads: the coarser pass would make its flat panels wavy.
PolygonMesh
quadsOnly(const RetopologyJob& job, const SampledPiece& piece, PolygonMesh direct, double quad, StopToken stop, float crease = 0)
{
   constexpr double few_triangles = 0.03;
   const auto triangles = std::ranges::count_if(direct.faces, [](const auto& face) { return !face.quad(); });
   if (static_cast<double>(triangles) <= few_triangles * static_cast<double>(direct.faces.size()))
   {
      return direct;
   }
   auto split = quadsOfSize(job, piece, quad, true, stop, crease);
   if (!split)
   {
      return direct;
   }
   const float before = deviation(direct, piece.grid), after = deviation(*split, piece.grid);
   // nearly as close as the direct quads, and no closer to the tolerance than a quarter of a cell: a fold that
   // stays within the tolerance would still show
   return (after <= before * 1.25f + piece.grid.cell_size / 4) ? std::move(*split) : direct;
}

/// \brief remeshes one piece with as many quads as keep it within its tolerance: from a few big quads, finer and
/// finer, each step sized from how far the last one strayed, then once between the last quads too big and the first
/// small enough, so the piece gets no more than it needs. Never coarser than `coarsest` or eight quads round its limbs. Notes a
/// piece that stays farther off within `ceiling` runtime triangles, and fails one that never closes.
std::expected<SizedQuads, std::string>
quadsWithin(const RetopologyJob& job, const SampledPiece& piece, double coarsest, size_t ceiling, StopToken stop)
{
   constexpr int attempts = 10;
   const double area = surfaceArea(piece.source);
   double quad = std::min<double>(copySize(piece.source) / 6, coarsest);  // at least about six quads across
   if (const double thin = thinPartQuad(piece.source, piece.grid); thin > 0)
   {
      quad = std::min(quad, thin);
   }
   double too_big = 0;  // the smallest quad size seen that strays too far
   bool thin = false;
   std::optional<SizedQuads> best, fits;
   float strayed = 0;
   std::string error;
   for (int attempt = 0; attempt < attempts; ++attempt)
   {
      if (2 * area / (quad * quad) > static_cast<double>(ceiling))
      {
         break;
      }
      auto quads = quadsOfSize(job, piece, quad, false, stop);
      if (stop.stopRequested())
      {
         return std::unexpected("Cancelled");
      }
      if (!quads)
      {
         if (piece.fallback)
         {
            return SizedQuads{*piece.fallback, 0};  // the part's exact profile mesh beats more and smaller quads
         }
         error = quads.error();
         if (fits)
         {
            break;
         }
         thin = true;
         quad *= 0.75;  // too big to close a thin part: try smaller ones
         continue;
      }
      // A thin plate (a splitter, a window) that collapsed into a lump still has its faces near the surface, since
      // both sides are close: it shows in the area it lost. A mesh that keeps the form keeps its area.
      constexpr double kept_area = 0.65;
      const double ratio = surfaceArea(quads->triangulate()) / std::max(area, 1e-9);
      if ((ratio < kept_area) && piece.fallback && !fits)
      {
         return SizedQuads{*piece.fallback, 0};  // a sheet the quads cannot hold: its exact profile mesh holds it
      }
      const float off = ratio < kept_area ? std::numeric_limits<float>::max() : deviation(*quads, piece.grid);
      thin |= (ratio < kept_area);
      if (off <= piece.tolerance)
      {
         fits = SizedQuads{std::move(*quads), quad, thin};
         // between the last size that strayed and this one, try once more in the middle of the quad counts
         if ((too_big == 0) || (too_big < quad * 1.2))
         {
            break;
         }
         const double between = std::sqrt(too_big * quad);
         too_big = 0;
         quad = between;
         continue;
      }
      if (fits)
      {
         break;  // the middle strayed: the finer quads stay
      }
      strayed = off;
      best = SizedQuads{std::move(*quads), quad, thin};
      too_big = quad;
      quad *= (ratio < kept_area) ? 0.6 : std::clamp(0.9 * std::sqrt(piece.tolerance / off), 0.35, 0.85);
   }
   if (fits)
   {
      return std::move(*fits);
   }
   if (!best)
   {
      return std::unexpected(error.empty() ? "Needs more than " + std::to_string(ceiling) + " triangles." : error);
   }
   char note[160];
   if (strayed == std::numeric_limits<float>::max())
   {
      std::snprintf(note, sizeof(note), "%s is too thin for quads of this size; it lost part of its surface.", piece.name.c_str());
   }
   else
   {
      std::snprintf(
         note, sizeof(note), "%s stays within %.2f mm of its surface, not %.2f mm.", piece.name.c_str(), strayed, piece.tolerance
      );
   }
   best->note = note;
   return std::move(*best);
}

/// \brief shares the budget among the pieces by surface area, so quads are about the same size on all of them,
/// after a floor for every piece.
std::vector<size_t> shareBudget(const std::vector<double>& areas, size_t budget)
{
   if (areas.empty())
   {
      return {};  // every piece has its planned mesh
   }
   const double total = std::accumulate(areas.begin(), areas.end(), 0.0);
   // A quarter of the budget goes to the floors, so a small piece such as a button gets enough quads to stay
   // round instead of the few its area would earn; no floor goes beyond a box of four by four quads per side.
   constexpr size_t round_piece = 192;
   const size_t floor = std::clamp(budget / (4 * areas.size()), smallest_piece, round_piece);
   const auto reserved = floor * areas.size();
   const double spare = budget > reserved ? static_cast<double>(budget - reserved) : 0.0;
   std::vector<size_t> shares;
   for (const auto area : areas)
   {
      shares.push_back(floor + static_cast<size_t>(spare * area / std::max(total, 1e-9)));
   }
   return shares;
}

/// \brief remeshes the pieces of a model that must fit `job.budget`: exact profile parts first, then the sampled
/// pieces share what is left by surface area, small pieces first, so one that needs more quads to close takes them
/// from the pieces still to come and the largest piece takes what is left.
std::expected<std::vector<std::optional<PolygonMesh>>, std::string> piecesWithinBudget(RetopologyJob& job, StopToken stop)
{
   auto& result = job.result;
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
         "Budget too small for " + std::to_string(job.pieces.size()) + " pieces. Use at least " +
         std::to_string(job.budget - remaining + smallest_piece * order.size()) +
         " triangles, fewer profile segments, or turn off separate pieces."
      );
   }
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
      auto mesh =
         retopologizeSurface(job, piece.grid, std::move(piece.source), settings, ceiling, piece.fallback, result, stop, piece.name);
      if (!mesh)
      {
         return std::unexpected(piece.name + ": " + mesh.error());
      }
      remaining -= std::min(remaining, mesh->runtimeTriangles());
      remaining_shares -= shares[k];
      meshes[order[k]] = std::move(*mesh);
   }
   return meshes;
}

/// \brief returns the objects with the most runtime triangles, largest first, as "name count" for a message.
std::string largest(const RetopologyJob& job, const std::vector<std::optional<PolygonMesh>>& meshes)
{
   std::vector<size_t> order(meshes.size());
   std::iota(order.begin(), order.end(), size_t{0});
   std::ranges::sort(order, std::greater{}, [&](size_t i) { return meshes[i]->runtimeTriangles(); });
   std::string names;
   for (size_t n = 0; n < std::min<size_t>(order.size(), 3); ++n)
   {
      names += (n ? ", " : "") + job.pieces[order[n]].name + " " + std::to_string(meshes[order[n]]->runtimeTriangles());
   }
   return names;
}
/// \brief remeshes the pieces of a model without a budget: each piece gets the quads its tolerance asks for, the big
/// pieces share the finest quad size any of them needs, and exact profile parts keep theirs.
std::expected<std::vector<std::optional<PolygonMesh>>, std::string> piecesWithinTolerance(RetopologyJob& job, StopToken stop)
{
   auto& result = job.result;
   // Each piece gets the quads its tolerance asks for; exact profile parts keep theirs.
   constexpr size_t largest_piece = 400000;
   std::vector<std::optional<PolygonMesh>> meshes(job.pieces.size());
   std::vector<double> quads(job.pieces.size(), 0.0);
   std::vector<bool> thin(job.pieces.size(), false);
   // A model gets about this many quads along its longest size at least, so its forms read the same in any export;
   // the tolerance only adds quads where a piece needs them.
   constexpr double across = 48;
   const Mesh all = wholeModel(job.pieces);
   const double coarsest = meshSize(all) / across;
   for (auto& piece : job.pieces)
   {
      if (piece.exact)
      {
         continue;
      }
      result.source += piece.source.triangleCount();
   }
   for (size_t i = 0; i < job.pieces.size(); ++i)
   {
      if (job.pieces[i].exact)
      {
         meshes[i] = std::move(job.pieces[i].exact);
      }
   }
   // The pieces are independent: each one is sized on its own thread, and the results are taken in piece order below,
   // so the same pieces, notes and errors come out as one after another.
   std::vector<std::expected<SizedQuads, std::string>> sized(job.pieces.size(), std::unexpected(std::string()));
   parallelFor(
      job.pieces.size(),
      [&](size_t i)
      {
         auto& piece = job.pieces[i];
         if (meshes[i])
         {
            return;  // an exact profile part
         }
         piece.plate = plateThickness(piece.source, piece.grid);
         sized[i] = quadsWithin(job, piece, coarsest, largest_piece, stop);
      }
   );
   for (size_t i = 0; i < job.pieces.size(); ++i)
   {
      if (meshes[i])
      {
         continue;
      }
      auto& piece = job.pieces[i];
      if (!sized[i])
      {
         // name the object, so the artist knows which one to fix
         return std::unexpected(stop.stopRequested() ? sized[i].error() : piece.name + ": " + sized[i].error());
      }
      if (!sized[i]->note.empty())
      {
         addNote(result, sized[i]->note);
      }
      meshes[i] = std::move(sized[i]->mesh);
      quads[i] = sized[i]->quad;
      thin[i] = sized[i]->thin;
   }
   // The big pieces of a model (a bear's body and head, a case and its lid: a quarter of the largest one's surface
   // or more) share one quad size, the finest any of them needs, and no piece is coarser than that: next to each
   // other, different sizes would show. Pieces with exact rings count for what is big too (a car's tyre), though
   // their own quads stay. A thin piece (a door a fraction of a millimetre thick) that needs small quads only to
   // stay closed keeps them to itself: they must not spread over a whole case.
   double biggest = 0;
   for (const auto& piece : job.pieces)
   {
      biggest = std::max(biggest, surfaceArea(piece.source));
   }
   double shared = 0;
   for (size_t i = 0; i < job.pieces.size(); ++i)
   {
      if ((quads[i] > 0) && !thin[i] && (surfaceArea(job.pieces[i].source) >= biggest / 4))
      {
         shared = shared > 0 ? std::min(shared, quads[i]) : quads[i];
      }
   }
   std::vector<std::optional<PolygonMesh>> finer(job.pieces.size());
   if (shared > 0)
   {
      parallelFor(
         job.pieces.size(),
         [&](size_t i)
         {
            if (quads[i] > shared * 1.15)
            {
               if (auto quads_at_shared = quadsOfSize(job, job.pieces[i], shared, false, stop))
               {
                  finer[i] = std::move(*quads_at_shared);
               }
            }
         }
      );
      for (size_t i = 0; i < job.pieces.size(); ++i)
      {
         if (finer[i])
         {
            meshes[i] = std::move(finer[i]);
            quads[i] = shared;
         }
      }
   }
   if (stop.stopRequested())
   {
      return std::unexpected("Cancelled");
   }
   parallelFor(
      job.pieces.size(),
      [&](size_t i)
      {
         if (quads[i] > 0)
         {
            float crease = 0;
            meshes[i] = followGentlerEdges(job, job.pieces[i], std::move(*meshes[i]), quads[i], stop, crease);
            meshes[i] = quadsOnly(job, job.pieces[i], std::move(*meshes[i]), quads[i], stop, crease);
         }
      }
   );
   if (stop.stopRequested())
   {
      return std::unexpected("Cancelled");
   }
   for (size_t i = 0; i < job.pieces.size(); ++i)
   {
      addCopies(*meshes[i], job.pieces[i].copies);
   }
   return meshes;
}

}  // namespace

size_t targetBudget(const RetopologyOptions& options)
{
   return options.budget ? options.budget : 8000;
}

std::expected<RetopologyResult, std::string> runRetopology(RetopologyJob job, StopToken stop)
{
   auto& result = job.result;
   if (!job.pieces.empty())
   {
      auto meshes = job.adaptive ? piecesWithinTolerance(job, stop) : piecesWithinBudget(job, stop);
      if (!meshes)
      {
         return std::unexpected(meshes.error());
      }
      size_t total = 0;
      for (const auto& mesh : *meshes)
      {
         total += mesh->runtimeTriangles();
      }
      char counted[96];
      std::snprintf(counted, sizeof(counted), "%zu runtime triangles for %zu objects.", total, job.pieces.size());
      addNote(result, counted);
      std::vector<WeldPiece> welded;
      for (size_t i = 0; i < job.pieces.size(); ++i)
      {
         welded.push_back({job.pieces[i].id, std::move(*(*meshes)[i]), SolidField::of(job.pieces[i].grid)});
      }
      if (job.weld)
      {
         weldPieces(welded, job.budget ? job.budget : std::numeric_limits<size_t>::max());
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
