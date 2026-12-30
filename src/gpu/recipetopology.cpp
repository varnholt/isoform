#include <cstdio>
#include <cstdlib>
#include "gpu/recipetopology.h"
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <limits>
#include <list>
#include <string>
#include <set>
#include <map>
#include "core/deformmesh.h"
#include "core/nodelibrary.h"
#include "core/nodetype.h"
#include "core/refinemesh.h"
#include "core/scene.h"
#include "core/solidfield.h"
#include "core/weldpieces.h"

namespace
{
// The exact mesh of a shape must enclose the volume of the shape as the scene draws it, or it is not that shape.
// It is compared with many segments, so a round shape is not short of anything only for being cut into few facets.
constexpr int checking_segments = 96;

double area(const PolygonMesh& mesh)
{
   double sum = 0;
   for (const auto& face : mesh.faces)
   {
      const auto& p = mesh.positions;
      const auto& c = face.corners;
      sum += 0.5 * glm::length(glm::cross(p[c[2]] - p[c[0]], p[c[3]] - p[c[1]]));  // a triangle repeats corner 2
   }
   return sum;
}

/// \brief says how the exact mesh of a shape differs from the shape as the scene draws it, or nothing when it is that
/// shape: its corners lie on the sampled surface (to the precision of the samples) and it holds about the same volume.
/// The volume alone is no test for small or thin shapes, which the samples make a little fatter or thinner.
}  // namespace

std::optional<std::string> differs(const PolygonMesh& exact, double sampled_volume, const SolidField& field, float cell)
{
   constexpr float most_off = 1.0f, mean_off = 0.3f;  // in sample cells
   constexpr double volume_tolerance = 0.1;
   double off = 0, sum = 0;
   for (const auto& p : exact.positions)
   {
      const auto sample = field.at(p);
      const double distance = sample ? std::abs(sample->value) : cell * 10.0;
      off = std::max(off, distance);
      sum += distance;
   }
   const double mean = exact.positions.empty() ? 0 : sum / exact.positions.size();
   if ((off > most_off * cell) || (mean > mean_off * cell))
   {
      return "mesh lies up to " + std::to_string(off / cell) + " cells (on average " + std::to_string(mean / cell) +
             ") off the drawn shape";
   }
   // Samples make a thin plate thinner or fatter by up to a cell, so its volume may differ by its area times a cell.
   const double volume = exact.triangulate().volume();
   if (std::abs(volume - sampled_volume) > (volume_tolerance * sampled_volume) + (area(exact) * cell))
   {
      return "mesh encloses " + std::to_string(static_cast<int>(std::lround(100 * volume / sampled_volume))) +
             "% of the drawn shape";
   }
   return std::nullopt;
}

/// \brief a solid built so far: its quad mesh and the distance field it was made from.
struct Solid
{
   PolygonMesh mesh;
   SolidField field;
};

/// \brief true when `p` lies inside the solid or less than `margin` outside it.
bool inside(const SolidField& field, glm::vec3 p, float margin = 0.f)
{
   const auto sample = field.at(p);
   return sample && (sample->value < margin);
}

/// \brief points spread over the faces of `mesh` about `spacing` apart, corners included: a big flat face has no
/// corner where a small part pokes into its middle, but these points find it.
std::vector<glm::vec3> spreadOver(const PolygonMesh& mesh, float spacing)
{
   std::vector<glm::vec3> points = mesh.positions;
   constexpr int most_steps = 64;
   for (const auto& face : mesh.faces)
   {
      const auto& p = mesh.positions;
      const auto& c = face.corners;
      const float size = std::max(glm::distance(p[c[0]], p[c[2]]), glm::distance(p[c[1]], p[c[3]]));
      const int steps = std::clamp(static_cast<int>(std::ceil(size / std::max(spacing, 1e-4f))), 1, most_steps);
      for (int i = 0; i <= steps; ++i)
      {
         for (int j = 0; j <= steps; ++j)
         {
            const float u = static_cast<float>(i) / steps, v = static_cast<float>(j) / steps;
            points.push_back(glm::mix(glm::mix(p[c[0]], p[c[1]], u), glm::mix(p[c[3]], p[c[2]], u), v));  // a triangle repeats corner 2
         }
      }
   }
   return points;
}

namespace
{
float medianEdge(const PolygonMesh& mesh);
}

/// \brief true when no point of either solid's faces lies inside the other: they do not touch, or only meet at
/// their skin. The faces are probed at the finer solid's edge length, not only at their corners.
bool apart(const Solid& a, const Solid& b)
{
   const float spacing = std::min(medianEdge(a.mesh), medianEdge(b.mesh));
   const auto anyInside = [&](const PolygonMesh& mesh, const SolidField& field)
   { return std::ranges::any_of(spreadOver(mesh, spacing), [&](glm::vec3 p) { return inside(field, p); }); };
   return !anyInside(a.mesh, b.field) && !anyInside(b.mesh, a.field);
}

/// \brief puts the faces of `b` next to those of `a` in one mesh, for solids that do not touch.
void append(PolygonMesh& a, const PolygonMesh& b)
{
   const auto offset = static_cast<uint32_t>(a.positions.size());
   a.positions.insert(a.positions.end(), b.positions.begin(), b.positions.end());
   for (auto face : b.faces)
   {
      for (auto& corner : face.corners)
      {
         corner += offset;
      }
      a.faces.push_back(face);
   }
}

bool placesCopies(const std::string& type_id)
{
   return (type_id == "mirror") || (type_id == "radial_symmetry") || (type_id == "array_grid") || (type_id == "array_circular");
}

namespace
{
/// \brief the mesh placed by `placement`; a mirrored copy gets its winding turned so it still faces out.
PolygonMesh placedMesh(PolygonMesh mesh, const glm::mat4& placement)
{
   for (auto& p : mesh.positions)
   {
      p = glm::vec3(placement * glm::vec4(p, 1));
   }
   if (glm::determinant(glm::mat3(placement)) < 0)
   {
      for (auto& face : mesh.faces)
      {
         auto& c = face.corners;
         if (face.quad())
         {
            std::swap(c[1], c[3]);
         }
         else
         {
            c = {c[0], c[2], c[1], c[1]};  // a triangle repeats its last corner
         }
      }
   }
   return mesh;
}

using Parts = std::vector<Solid>;

float medianEdge(const PolygonMesh& mesh)
{
   std::vector<float> lengths;
   for (const auto& face : mesh.faces)
   {
      const int count = face.cornerCount();
      for (int k = 0; k < count; ++k)
      {
         lengths.push_back(glm::distance(mesh.positions[face.corners[k]], mesh.positions[face.corners[(k + 1) % count]]));
      }
   }
   if (lengths.empty())
   {
      return 0.f;
   }
   std::nth_element(lengths.begin(), lengths.begin() + lengths.size() / 2, lengths.end());
   return lengths[lengths.size() / 2];
}

/// \brief `mesh` with the edges that pass near `other` cut to about the edge length of `other`, when those are
/// clearly longer: a hole or a slot smaller than the faces it goes into then finds corners round it to join to, and
/// faces elsewhere keep their size (a flat face away from every join stays as coarse as it is).
PolygonMesh finerNear(const PolygonMesh& mesh, const PolygonMesh& other)
{
   const float spacing = medianEdge(other);
   if ((spacing <= 0.f) || other.positions.empty())
   {
      return mesh;
   }
   glm::vec3 low(std::numeric_limits<float>::max()), high(-std::numeric_limits<float>::max());
   for (const auto& p : other.positions)
   {
      low = glm::min(low, p);
      high = glm::max(high, p);
   }
   low -= spacing;
   high += spacing;
   const auto& positions = mesh.positions;
   // the edges of every face whose box meets the part's: a big face with the part in its middle is cut too
   std::set<std::pair<uint32_t, uint32_t>> near_edges;
   for (const auto& face : mesh.faces)
   {
      glm::vec3 face_low(std::numeric_limits<float>::max()), face_high(-std::numeric_limits<float>::max());
      const int count = face.cornerCount();
      for (int k = 0; k < count; ++k)
      {
         face_low = glm::min(face_low, positions[face.corners[k]]);
         face_high = glm::max(face_high, positions[face.corners[k]]);
      }
      if (glm::all(glm::lessThanEqual(face_low, high)) && glm::all(glm::greaterThanEqual(face_high, low)))
      {
         for (int k = 0; k < count; ++k)
         {
            const uint32_t u = face.corners[k], v = face.corners[(k + 1) % count];
            near_edges.emplace(std::min(u, v), std::max(u, v));
         }
      }
   }
   return refineEdges(
      mesh,
      [&](uint32_t u, uint32_t v)
      {
         const bool near = near_edges.contains({std::min(u, v), std::max(u, v)});
         const float length = glm::distance(positions[u], positions[v]);
         if (!near || (length < 1.5f * spacing))
         {
            return 1;
         }
         return static_cast<int>(std::ceil(length / spacing));
      }
   );
}

/// \brief with RECIPE_DUMP=<dir> set, writes the operands of a join that failed into their own folder, so the case
/// can be replayed in a test: the piece (faces and corners as text), its distance field sampled on a grid, and the
/// join parameters in case.txt. Nothing is written without the variable.
class CaseDump
{
public:
   static void write(const std::string& name, const Solid& built, const Solid& part, const std::string& join_text, const PolygonMesh& finer,
                     const PolygonMesh& rows, const SolidField& part_field)
   {
      const char* root = std::getenv("RECIPE_DUMP");
      if (!root || !*root)
      {
         return;
      }
      static int count = 0;
      std::string safe;
      for (const char c : name)
      {
         safe += std::isalnum(static_cast<unsigned char>(c)) ? c : '_';
      }
      const std::filesystem::path dir = std::filesystem::path(root) / (std::to_string(++count) + "_" + safe);
      std::filesystem::create_directories(dir);
      std::ofstream(dir / "case.txt") << join_text << "\n";
      writePiece(dir / "built_mesh.txt", built.mesh);
      const auto region = bounds(part.mesh);  // the cut only looks near the cutter, so the field is sampled finely there
      writeField(dir / "built_field.txt", built.field, region.min - glm::vec3(3.f), region.max + glm::vec3(3.f));
      writePiece(dir / "part_mesh.txt", part.mesh);
      writeField(dir / "part_field.txt", part_field, region.min - glm::vec3(3.f), region.max + glm::vec3(3.f));
      writePiece(dir / "finer_mesh.txt", finer);
      writePiece(dir / "rows_mesh.txt", rows);
   }

private:
   static void writePiece(const std::filesystem::path& file, const PolygonMesh& mesh)
   {
      std::ofstream out(file);
      out << "positions " << mesh.positions.size() << "\n";
      for (const auto& p : mesh.positions)
      {
         out << std::setprecision(9) << p.x << " " << p.y << " " << p.z << "\n";
      }
      out << "faces " << mesh.faces.size() << "\n";
      for (const auto& face : mesh.faces)
      {
         out << face.cornerCount();
         for (int k = 0; k < face.cornerCount(); ++k)
         {
            out << " " << face.corners[k];
         }
         out << "\n";
      }
   }

   /// \brief the field sampled on a grid around the piece, fine enough for its grids and at most about 8 million
   /// samples. The grid is written as: size, origin, cell size, then one value per sample (x fastest).
   static void writeField(const std::filesystem::path& file, const SolidField& field, glm::vec3 low, glm::vec3 high)
   {
      float cell = 0.125f;
      for (const auto* grid : field.grids())
      {
         cell = std::min(cell, grid->cell_size);
      }
      const auto samples = [&](float c)
      {
         const glm::vec3 n = glm::ceil((high - low) / c);
         return n.x * n.y * n.z;
      };
      while (samples(cell) > 8e6f)
      {
         cell *= 1.25f;
      }
      const glm::ivec3 size = glm::ivec3(glm::ceil((high - low) / cell)) + 1;
      std::ofstream out(file);
      out << "size " << size.x << " " << size.y << " " << size.z << "\n";
      out << std::setprecision(9) << "origin " << low.x << " " << low.y << " " << low.z << "\n";
      out << "cell " << cell << "\n";
      for (int z = 0; z < size.z; ++z)
      {
         for (int y = 0; y < size.y; ++y)
         {
            for (int x = 0; x < size.x; ++x)
            {
               const auto sample = field.at(low + cell * glm::vec3(x, y, z));
               out << (sample ? sample->value : 1e6f) << "\n";
            }
         }
      }
   }

   struct Box
   {
      glm::vec3 min{std::numeric_limits<float>::max()}, max{std::numeric_limits<float>::lowest()};
   };

   static Box bounds(const PolygonMesh& mesh)
   {
      Box box;
      for (const auto& p : mesh.positions)
      {
         box.min = glm::min(box.min, p);
         box.max = glm::max(box.max, p);
      }
      return box;
   }
};

class Recipe
{
public:
   Recipe(const NodeLibrary& library, float quad, float split, const RecipeSources& sources)
       : _library(library), _quad(quad), _split(split), _sources(sources)
   {
   }

   std::optional<Solid> fold(const std::vector<const SceneObject*>& objects)
   {
      std::optional<Solid> built;
      for (const auto* object : objects)
      {
         if (built && cutMisses(*built, *object))
         {
            continue;
         }
         auto parts = (object->kind == SceneObject::Kind::Group) ? group(*object) : shape(*object);
         if (!parts)
         {
            return std::nullopt;
         }
         for (auto& part : *parts)  // a shape with copy modifiers gives each copy as a part of its own
         {
            if (!built)
            {
               built = std::move(part);  // the first object is the base, whatever its operation says
            }
            else if (!combine(*built, std::move(part), *object))
            {
               return std::nullopt;
            }
         }
      }
      if (!built)
      {
         why = "nothing to build";
      }
      return built;
   }

   std::string why;

private:
   /// \brief the shape or group `id` sampled alone, sampled once however often it is asked for.
   const ShapeSample* sampled(int id)
   {
      auto [at, added] = _samples.try_emplace(id);
      if (added)
      {
         at->second = _sources.sample_alone(id);
      }
      return at->second ? &*at->second : nullptr;
   }

   /// \brief the shape `id` sampled alone with its own copies switched off: one copy.
   const ShapeSample* sampledOnce(int id)
   {
      auto [at, added] = _once.try_emplace(id);
      if (added)
      {
         at->second = _sources.sample_once ? _sources.sample_once(id) : std::nullopt;
      }
      return at->second ? &*at->second : nullptr;
   }

   /// \brief the grid of one copy moved by `placement` (a rigid move): the grid itself shifted for a plain move,
   /// otherwise resampled from it on a grid round the moved copy.
   const DistanceGrid& placedGrid(const DistanceGrid& once, const glm::mat4& placement)
   {
      DistanceGrid grid;
      const glm::mat3 linear(placement);
      float off_identity = 0;
      for (int i = 0; i < 3; ++i)
      {
         for (int j = 0; j < 3; ++j)
         {
            off_identity = std::max(off_identity, std::abs(linear[i][j] - ((i == j) ? 1.f : 0.f)));
         }
      }
      if (off_identity < 1e-5f)
      {
         grid = once;
         grid.origin = glm::vec3(placement * glm::vec4(once.origin, 1));
      }
      else
      {
         const glm::vec3 far = once.origin + glm::vec3(once.size - 1) * once.cell_size;
         glm::vec3 low(std::numeric_limits<float>::max()), high(-std::numeric_limits<float>::max());
         for (int k = 0; k < 8; ++k)
         {
            const glm::vec3 corner((k & 1) ? far.x : once.origin.x, (k & 2) ? far.y : once.origin.y, (k & 4) ? far.z : once.origin.z);
            const glm::vec3 moved(placement * glm::vec4(corner, 1));
            low = glm::min(low, moved);
            high = glm::max(high, moved);
         }
         grid.cell_size = once.cell_size;
         grid.origin = low;
         grid.size = glm::ivec3(glm::ceil((high - low) / once.cell_size)) + 1;
         grid.values.resize(static_cast<size_t>(grid.size.x) * grid.size.y * grid.size.z);
         const auto field = SolidField::of(once);
         const glm::mat4 back = glm::inverse(placement);
         size_t index = 0;
         for (int z = 0; z < grid.size.z; ++z)
         {
            for (int y = 0; y < grid.size.y; ++y)
            {
               for (int x = 0; x < grid.size.x; ++x)
               {
                  const glm::vec3 p = grid.origin + glm::vec3(x, y, z) * grid.cell_size;
                  const auto sample = field.at(glm::vec3(back * glm::vec4(p, 1)));
                  grid.values[index++] = sample ? sample->value : grid.cell_size * 10.f;
               }
            }
         }
      }
      _placed.push_back(std::move(grid));
      return _placed.back();
   }

   /// \brief true for a cut (a shape or a whole group) that does not reach the solid built so far: no corner of the solid lies inside
   /// the cut and no point of the cut's sampled surface inside the solid. It changes nothing and needs no mesh.
   bool cutMisses(const Solid& built, const SceneObject& object)
   {
      const auto* type = _library.find(object.operation.type_id);
      if (!type || (type->mode != BooleanMode::Subtract))
      {
         return false;
      }
      const auto* sample = sampled(object.id);
      if (!sample)
      {
         return true;  // nothing drawn, nothing cut
      }
      // A blended cut reaches as far as its radius beyond its surface.
      const auto blending = blendOf(*type, object);
      const float reach = blending ? blending->second : 0.f;
      const auto field = SolidField::of(sample->grid);
      return std::ranges::none_of(built.mesh.positions, [&](glm::vec3 p) { return inside(field, p, reach); }) &&
             std::ranges::none_of(sample->surface, [&](glm::vec3 p) { return inside(built.field, p, reach); });
   }

   /// \brief a shape's exact quad mesh, checked against the shape sampled alone, with its sampled field; a shape
   /// whose modifiers place copies of it (arrays, mirror) gives each whole copy, placed, with a field of its own.
   std::optional<Parts> shape(const SceneObject& object)
   {
      const auto& name = object.name;
      if (object.kind != SceneObject::Kind::Shape)
      {
         why = name + ": not a plain shape";
         return std::nullopt;
      }
      SceneObject single = object;
      std::erase_if(single.modifiers, [](const NodeInstance& modifier) { return modifier.enabled && placesCopies(modifier.type_id); });
      const bool copied = single.modifiers.size() != object.modifiers.size();
      const auto& modifiers = single.modifiers;
      const bool profile_modifier = (modifiers.size() == 1) && modifiers.front().enabled &&
                                    ((modifiers.front().type_id == "extrude") || (modifiers.front().type_id == "revolve"));
      if (!modifiers.empty() && !profile_modifier && !hasDeformingModifiers(single))
      {
         why = name + ": modifiers other than one extrude or revolve";
         return std::nullopt;
      }
      auto exact = _sources.exact_in_world(single, 0);
      const auto fine = _sources.exact_in_world(single, checking_segments);
      if (!exact || !fine)
      {
         why = name + ": no exact mesh for " + object.shape.type_id;
         return std::nullopt;
      }
      const auto* sample = copied ? sampledOnce(object.id) : sampled(object.id);
      if (!sample || (sample->volume <= 0))
      {
         why = name + ": nothing sampled";
         return std::nullopt;
      }
      const auto field = SolidField::of(sample->grid);
      if (const auto problem = differs(*fine, sample->volume, field, sample->grid.cell_size))
      {
         why = name + ": " + *problem;
         return std::nullopt;
      }
      // Flat faces are split to about `split` long edges, like the round parts whose rings are about a quad long: the
      // quads of the whole model come out even, and the caller sizes `split` so the part takes its share of the budget.
      auto mesh = (_split > 0) ? refineToEdgeLength(*exact, _split) : std::move(*exact);
      const auto distance = exactDistance(object, copied, *sample);
      if (!copied)
      {
         return Parts{Solid{std::move(mesh), distance ? SolidField::of(distance, &sample->grid) : field}};
      }
      const auto placements = _sources.copies ? _sources.copies(object, fine->positions) : std::nullopt;
      if (!placements || placements->empty())
      {
         why = name + ": copies that would be clipped or cannot be placed whole";
         return std::nullopt;
      }
      Parts parts;
      for (const auto& placement : *placements)
      {
         const auto& grid = placedGrid(sample->grid, placement);
         const glm::mat4 back = glm::inverse(placement);  // a copy is placed rigidly: distances stay as they are
         parts.push_back(Solid{
            placedMesh(mesh, placement),
            distance ? SolidField::of([distance, back](glm::vec3 p) { return distance(glm::vec3(back * glm::vec4(p, 1))); }, &grid)
                     : SolidField::of(grid)
         });
      }
      return parts;
   }

   /// \brief the exact distance of a shape (one copy when `once`), when the CPU can evaluate it and it agrees with the
   /// shape as sampled: every sampled surface point lies within a cell of its surface. Otherwise empty, and the
   /// sampled grid stands in.
   std::function<float(glm::vec3)> exactDistance(const SceneObject& object, bool once, const ShapeSample& sample)
   {
      if (!_sources.exact_distance || std::getenv("RECIPE_GRID"))  // RECIPE_GRID: sampled grids only, to compare
      {
         return {};
      }
      auto distance = _sources.exact_distance(object, once);
      if (!distance)
      {
         return {};
      }
      constexpr size_t most_checked = 4096;
      const size_t step = std::max<size_t>(1, sample.surface.size() / most_checked);
      for (size_t i = 0; i < sample.surface.size(); i += step)
      {
         if (std::abs(distance(sample.surface[i])) > sample.grid.cell_size)
         {
            if (std::getenv("RECIPE_LOG"))
            {
               std::fprintf(stderr, "  %s: exact distance disagrees with the samples, grid kept\n", object.name.c_str());
            }
            return {};
         }
      }
      return distance;
   }

   /// \brief a group without modifiers: its visible children combined in order.
   std::optional<Parts> group(const SceneObject& object)
   {
      if (std::ranges::any_of(object.modifiers, [](const auto& modifier) { return modifier.enabled; }))
      {
         why = object.name + ": group with modifiers";
         return std::nullopt;
      }
      std::vector<const SceneObject*> children;
      for (const auto& child : object.children)
      {
         if (child.visible && hasVisibleGeometry(child))
         {
            children.push_back(&child);
         }
      }
      auto built = fold(children);
      if (!built)
      {
         return std::nullopt;
      }
      Parts parts;
      parts.push_back(std::move(*built));
      return parts;
   }

   /// \brief the blend of an operation and its radius: none for a blend style the recipe cannot build.
   static std::optional<std::pair<Blend, float>> blendOf(const NodeType& type, const SceneObject& object)
   {
      const float radius = object.operation.values.empty() ? 0.f : object.operation.values.front().x;
      if (type.blend.empty() || (type.blend == "sharp"))
      {
         return std::pair{Blend::Sharp, 0.f};
      }
      if (type.blend == "smooth")
      {
         return std::pair{Blend::Smooth, radius};
      }
      if (type.blend == "chamfer")
      {
         return std::pair{Blend::Chamfer, radius};
      }
      return std::nullopt;
   }

   /// \brief combines `part` into `built` with the operation of `object`. Blends narrower than half a quad would not
   /// show between the quads and are made sharp; wider ones get a fillet or bevel band along the crossing. Reasons for
   /// failed blends start with "blend:" so they can be told from sharp joins that do not close.
   bool combine(Solid& built, Solid part, const SceneObject& object)
   {
      const auto* type = _library.find(object.operation.type_id);
      const auto blending = type ? blendOf(*type, object) : std::nullopt;
      if (!blending)
      {
         why = object.name + ": operation " + object.operation.type_id + " is beyond the recipe";
         return false;
      }
      auto [blend, radius] = *blending;
      const bool small = (blend != Blend::Sharp) && (radius < _quad / 2);
      if (small)
      {
         blend = Blend::Sharp;
         radius = 0;
      }
      if (std::getenv("RECIPE_LOG"))
      {
         std::fprintf(stderr, "  join %s: %s radius %.3f (quad %.3f)\n", object.name.c_str(), type->blend.c_str(), blending->second, _quad);
      }
      const bool cut = (type->mode == BooleanMode::Subtract);
      const Join join = (type->mode == BooleanMode::Union) ? Join::Unite : Join::Intersect;
      const auto weld = [&](const PolygonMesh& a_mesh, const PolygonMesh& b_mesh)
      {
         const WeldPiece a{0, a_mesh, built.field};
         const WeldPiece b = cut ? complement(WeldPiece{0, b_mesh, part.field}) : WeldPiece{0, b_mesh, part.field};
         return (blend == Blend::Sharp) ? weldOverlap(a, b, join) : blendOverlap(a, b, join, blend, radius);
      };
      const auto started = std::chrono::steady_clock::now();
      auto joined = weld(built.mesh, part.mesh);
      PolygonMesh finer, rows;
      if (!joined)
      {
         // A part smaller than the faces it meets (a speaker hole in a big flat face) needs corners round it, and
         // a part whose faces are long (a tall cylinder) needs rows of about a quad to find where it crosses.
         finer = finerNear(built.mesh, part.mesh);
         rows = refineToEdgeLength(part.mesh, 4.f / 3.f * _quad);
         if ((finer.faces.size() != built.mesh.faces.size()) || (rows.faces.size() != part.mesh.faces.size()))
         {
            joined = weld(finer, rows);
         }
      }
      if (std::getenv("RECIPE_LOG"))
      {
         const std::chrono::duration<double> took = std::chrono::steady_clock::now() - started;
         std::fprintf(stderr, "  join %s: %s after %.1f s\n", object.name.c_str(), joined ? "closed" : "open", took.count());
      }
      if (joined)
      {
         built.mesh = std::move(*joined);
      }
      else if ((type->mode == BooleanMode::Union) && apart(built, part))
      {
         append(built.mesh, part.mesh);  // two solids side by side
      }
      else if (!cut || !apart(built, part))  // a cut that misses changes nothing
      {
         const std::string join_text = "object " + object.name + "\nblend " + type->blend + " radius " + std::to_string(blending->second) + " made_sharp " +
                                       std::to_string(small ? 1 : 0) + "\nquad " + std::to_string(_quad) + "\njoin " +
                                       std::string(join == Join::Unite ? "unite" : "intersect") + "\ncut " + std::to_string(cut ? 1 : 0) +
                                       "\nrefined_pair_present " + std::to_string(finer.faces.empty() ? 0 : 1);
         CaseDump::write(object.name, built, part, join_text, finer, rows, part.field);
         const std::string what = cut ? "cut" : (join == Join::Unite) ? "union join" : "intersection";
         why = (blend != Blend::Sharp) ? "blend: " + object.name + ": " + type->blend + " " + what + " of radius " +
                                             std::to_string(radius) + " does not close"
               : small ? object.name + ": " + what + " does not close (" + type->blend + " radius " +
                            std::to_string(blending->second) + " made sharp)"
                       : object.name + ": " + what + " does not close";
         return false;
      }
      built.field = joinedField(built.field, cut ? part.field.complement() : part.field, join, blend, radius);
      return true;
   }

   const NodeLibrary& _library;
   float _quad = 0;
   float _split = 0;
   const RecipeSources& _sources;
   std::map<int, std::optional<ShapeSample>> _samples;  // by shape; the fields point into these grids, which stay put
   std::map<int, std::optional<ShapeSample>> _once;     // by shape, sampled with its own copies off
   std::list<DistanceGrid> _placed;                     // the grids of placed copies, which stay put too
};
}  // namespace

std::optional<PolygonMesh> recipeMesh(
   const Scene& scene,
   const NodeLibrary& library,
   const std::vector<int>& ordered,
   float quad,
   float split,
   const RecipeSources& sources,
   std::string& why
)
{
   std::vector<const SceneObject*> objects;
   for (const int id : ordered)
   {
      if (const auto* object = scene.find(id))
      {
         objects.push_back(object);
      }
   }
   Recipe recipe(library, quad, split, sources);
   auto built = recipe.fold(objects);
   why = recipe.why;
   if (!built)
   {
      return std::nullopt;
   }
   return std::move(built->mesh);
}
