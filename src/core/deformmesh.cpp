#include "core/deformmesh.h"

#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>
#include <functional>
#include <map>
#include <numbers>
#include <optional>
#include <set>

#include <glm/glm.hpp>

#include "core/refinemesh.h"
#include "core/revolvemesh.h"

namespace
{

using Field = std::function<float(glm::vec3)>;

bool isDeformer(const std::string& type)
{
   return type == "elongate" || type == "taper" || type == "twist" || type == "bend" || type == "inflate" || type == "shell";
}

float radians(float degrees)
{
   return degrees * std::numbers::pi_v<float> / 180.f;
}

float value(const NodeInstance& node, size_t index, float fallback)
{
   return (index < node.values.size()) ? node.values[index].x : fallback;
}

// The enabled modifiers, split into those that stay with the shape's own mesh (bottom) and the deformers on top.
struct Stack
{
   std::vector<NodeInstance> below;
   std::vector<NodeInstance> deformers;
};

std::optional<Stack> splitStack(const SceneObject& object)
{
   Stack stack;
   for (const auto& modifier : object.modifiers)
   {
      if (!modifier.enabled)
      {
         continue;
      }
      if (isDeformer(modifier.type_id))
      {
         stack.deformers.push_back(modifier);
      }
      else if (stack.deformers.empty())
      {
         stack.below.push_back(modifier);
      }
      else
      {
         return std::nullopt;  // a deformer under a modifier that is not mapped here
      }
   }
   return stack;
}

// ---- CPU copies of the shader code, for snapping onto the true surface ----

float taperScale(const NodeInstance& taper, float z)
{
   const float amount = value(taper, 0, 0.5f), height = value(taper, 1, 20.f), curve = value(taper, 2, 1.f);
   const float t = std::clamp(z / height + 0.5f, 0.f, 1.f);
   const float f = value(taper, 3, 0.f) != 0 ? t * t * (3.f - 2.f * t) : t;
   return 1.f - amount * std::pow(f, curve);
}

// library/modifiers/*.glsl warp(p): where the shape below is asked for point p
glm::vec3 warp(const NodeInstance& modifier, glm::vec3 p)
{
   const auto& type = modifier.type_id;
   if (type == "elongate")
   {
      const glm::vec3 h = 0.5f * (modifier.values.empty() ? glm::vec3(0) : modifier.values[0]);
      return p - glm::clamp(p, -h, h);
   }
   if (type == "taper")
   {
      return {glm::vec2(p) / taperScale(modifier, p.z), p.z};
   }
   if (type == "twist")
   {
      const float a = -radians(value(modifier, 0, 90.f)) * p.z / value(modifier, 1, 20.f);
      return {std::cos(a) * p.x - std::sin(a) * p.y, std::sin(a) * p.x + std::cos(a) * p.y, p.z};
   }
   if (type == "bend")
   {
      const float a = radians(value(modifier, 0, 45.f)) * p.x / value(modifier, 1, 40.f);
      return {std::cos(a) * p.x + std::sin(a) * p.z, p.y, -std::sin(a) * p.x + std::cos(a) * p.z};
   }
   return p;
}

// library/modifiers/*.glsl adjust(d, p): the distance the shape below reported, corrected at this level's point p
float adjust(const NodeInstance& modifier, float d, glm::vec3 p)
{
   const auto& type = modifier.type_id;
   if (type == "inflate")
   {
      return d - value(modifier, 0, 1.f);
   }
   if (type == "shell")
   {
      const float thickness = value(modifier, 0, 1.2f);
      return std::abs(d + 0.5f * thickness) - 0.5f * thickness;
   }
   if (type == "twist")
   {
      const float rate = std::abs(radians(value(modifier, 0, 90.f))) / value(modifier, 1, 20.f);
      return d / std::sqrt(1.f + rate * rate * (p.x * p.x + p.y * p.y));
   }
   if (type == "bend")
   {
      const float rate = std::abs(radians(value(modifier, 0, 45.f))) / value(modifier, 1, 40.f);
      return d / (1.f + rate * glm::length(glm::vec2(p.x, p.z)));
   }
   if (type == "taper")
   {
      const float amount = value(modifier, 0, 0.5f), height = value(modifier, 1, 20.f), curve = value(modifier, 2, 1.f);
      const bool ease = value(modifier, 3, 0.f) != 0;
      const float s = taperScale(modifier, p.z);
      const float reach = std::abs(d) * std::min(s, 1.f);
      const float lo = std::clamp((p.z - reach) / height + 0.5f, 0.f, 1.f);
      const float hi = std::clamp((p.z + reach) / height + 0.5f, 0.f, 1.f);
      const float peak = std::clamp(0.5f, lo, hi);
      const float slope = ease ? 6.f * peak * (1.f - peak) : 1.f;
      const float f = ease ? hi * hi * (3.f - 2.f * hi) : hi;
      const float rate = (lo == hi) ? 0.f : std::abs(amount) * curve * std::pow(std::max(f, 1e-6f), curve - 1.f) * slope / height;
      const float shear = glm::length(glm::vec2(p)) * rate / s;
      const float bound = std::sqrt(1.f + shear * shear + s * s);
      const float step = std::abs(d) * s / (bound + std::abs(d) * rate);
      return (d < 0 ? -1.f : (d > 0 ? 1.f : 0.f)) * std::min(step, reach);
   }
   return d;
}

// the distance of the few shapes whose shader is copied here; nothing for the rest
std::optional<Field> shapeField(const SceneObject& shape)
{
   const auto& type = shape.shape.type_id;
   const auto& values = shape.shape.values;
   if (type == "sphere" && values.size() >= 3 && values[1].x == 0)
   {
      const float radius = values[0].x, lift = values[2].x != 0 ? radius : 0.f;
      return [=](glm::vec3 p) { return glm::length(p - glm::vec3(0, 0, lift)) - radius; };
   }
   if (type == "box" && values.size() >= 3)
   {
      const glm::vec3 half = 0.5f * glm::vec3(values[1].x, values[0].x, values[2].x);
      return [=](glm::vec3 p)
      {
         const glm::vec3 q = glm::abs(p - glm::vec3(0, 0, half.z)) - half;
         return glm::length(glm::max(q, 0.f)) + std::min(std::max(q.x, std::max(q.y, q.z)), 0.f);
      };
   }
   if (type == "ellipsoid" && !values.empty())
   {
      const glm::vec3 radii = values[0];
      return [=](glm::vec3 p)
      {
         const float k0 = glm::length(p / radii), k1 = glm::length(p / (radii * radii));
         return k0 * (k0 - 1.f) / std::max(k1, 1e-9f);
      };
   }
   return std::nullopt;
}

float stackField(const Field& shape, const std::vector<NodeInstance>& modifiers, glm::vec3 p)
{
   std::vector<glm::vec3> levels(modifiers.size());
   for (size_t i = modifiers.size(); i-- > 0;)
   {
      levels[i] = p;
      p = warp(modifiers[i], p);
   }
   float d = shape(p);
   for (size_t i = 0; i < modifiers.size(); ++i)
   {
      d = adjust(modifiers[i], d, levels[i]);
   }
   return d;
}

// ---- forward maps: where a point of the surface below ends up ----

glm::vec3 taperForward(const NodeInstance& taper, glm::vec3 q)
{
   return {glm::vec2(q) * taperScale(taper, q.z), q.z};
}

glm::vec3 twistForward(const NodeInstance& twist, glm::vec3 q)
{
   // the shader turns the query point by -angle * z / height, so the surface turns the other way
   const float b = radians(value(twist, 0, 90.f)) * q.z / value(twist, 1, 20.f);
   return {std::cos(b) * q.x - std::sin(b) * q.y, std::sin(b) * q.x + std::cos(b) * q.y, q.z};
}

glm::vec3 bendForward(const NodeInstance& bend, glm::vec3 q)
{
   // The shader turns (x, z) by an angle that depends on x itself, so x is found by Newton's method:
   // x = cos(k x) qx - sin(k x) qz, then z follows from the same turn.
   const float k = radians(value(bend, 0, 45.f)) / value(bend, 1, 40.f);
   float x = q.x;
   for (int i = 0; i < 30; ++i)
   {
      const float c = std::cos(k * x), s = std::sin(k * x);
      const float h = x - (c * q.x - s * q.z);
      const float slope = 1.f + k * (s * q.x + c * q.z);
      const float step = h / (std::abs(slope) > 1e-6f ? slope : 1e-6f);
      x -= step;
      if (std::abs(step) < 1e-7f * (1.f + std::abs(x)))
      {
         break;
      }
   }
   const float c = std::cos(k * x), s = std::sin(k * x);
   return {x, q.y, s * q.x + c * q.z};
}

// ---- mesh helpers ----

std::vector<uint32_t> cornersOf(const PolygonFace& face)
{
   std::vector<uint32_t> corners(face.corners.begin(), face.corners.begin() + face.cornerCount());
   return corners;
}

void addPolygon(PolygonMesh& mesh, const std::vector<uint32_t>& c)
{
   if (c.size() == 3)
   {
      mesh.faces.push_back({{c[0], c[1], c[2], c[2]}});
   }
   else if (c.size() == 4)
   {
      mesh.faces.push_back({{c[0], c[1], c[2], c[3]}});
   }
   else if (c.size() == 5)
   {
      mesh.faces.push_back({{c[0], c[1], c[2], c[3]}});
      mesh.faces.push_back({{c[0], c[3], c[4], c[4]}});
   }
}

std::vector<glm::vec3> vertexNormals(const PolygonMesh& mesh)
{
   std::vector<glm::vec3> normals(mesh.positions.size(), glm::vec3(0));
   for (const auto& face : mesh.faces)
   {
      const auto& p = mesh.positions;
      const auto& c = face.corners;
      // twice the area times the normal: the cross product of the diagonals, which also holds for a triangle
      // (its corner 3 repeats corner 2)
      const glm::vec3 area = glm::cross(p[c[2]] - p[c[0]], p[c[3]] - p[c[1]]);
      for (int k = 0; k < face.cornerCount(); ++k)
      {
         normals[c[k]] += area;
      }
   }
   for (auto& n : normals)
   {
      const float length = glm::length(n);
      n = length > 0 ? n / length : glm::vec3(0, 0, 1);
   }
   return normals;
}

void offsetAlongNormals(PolygonMesh& mesh, float distance)
{
   const auto normals = vertexNormals(mesh);
   for (size_t i = 0; i < mesh.positions.size(); ++i)
   {
      mesh.positions[i] += distance * normals[i];
   }
}

// Stretch along one axis: the mesh is cut at the plane through the middle, the halves move apart by `length`, and
// rows of quads about `edge` long fill the gap, one row of columns per corner on the cut.
void stretch(PolygonMesh& mesh, int axis, float length, float edge)
{
   const float half = 0.5f * length;
   float extent = 0;
   for (const auto& p : mesh.positions)
   {
      extent = std::max(extent, std::abs(p[axis]));
   }
   const float eps = 1e-5f * std::max(extent, 1e-3f);
   for (auto& p : mesh.positions)
   {
      if (std::abs(p[axis]) < eps)
      {
         p[axis] = 0;
      }
   }
   const auto side = [&](uint32_t v) { return (mesh.positions[v][axis] > 0) - (mesh.positions[v][axis] < 0); };

   // cut every face into a part below and a part above the plane; a crossing edge gets one new corner
   std::map<std::pair<uint32_t, uint32_t>, uint32_t> crossings;
   const auto crossing = [&](uint32_t a, uint32_t b)
   {
      const auto key = std::minmax(a, b);
      if (const auto found = crossings.find(key); found != crossings.end())
      {
         return found->second;
      }
      const glm::vec3 pa = mesh.positions[a], pb = mesh.positions[b];
      glm::vec3 point = glm::mix(pa, pb, pa[axis] / (pa[axis] - pb[axis]));
      point[axis] = 0;
      mesh.positions.push_back(point);
      return crossings[key] = static_cast<uint32_t>(mesh.positions.size() - 1);
   };
   std::vector<std::pair<std::vector<uint32_t>, int>> pieces;  // corners and side (-1 or +1)
   for (const auto& face : mesh.faces)
   {
      const auto corners = cornersOf(face);
      std::vector<uint32_t> below, above;
      for (size_t i = 0; i < corners.size(); ++i)
      {
         const uint32_t v = corners[i], w = corners[(i + 1) % corners.size()];
         if (side(v) <= 0)
         {
            below.push_back(v);
         }
         if (side(v) >= 0)
         {
            above.push_back(v);
         }
         if (side(v) * side(w) < 0)
         {
            const uint32_t cut = crossing(v, w);
            below.push_back(cut);
            above.push_back(cut);
         }
      }
      const bool flat = std::ranges::all_of(corners, [&](uint32_t v) { return side(v) == 0; });
      if (flat)
      {
         pieces.push_back({corners, 1});
         continue;
      }
      const bool has_below = std::ranges::any_of(below, [&](uint32_t v) { return side(v) < 0; });
      const bool has_above = std::ranges::any_of(above, [&](uint32_t v) { return side(v) > 0; });
      if (has_below)
      {
         pieces.push_back({below, -1});
      }
      if (has_above)
      {
         pieces.push_back({above, 1});
      }
   }

   // the side of every corner, taken now: making a column moves its corner off the plane
   std::vector<int> sides(mesh.positions.size());
   for (uint32_t v = 0; v < sides.size(); ++v)
   {
      sides[v] = side(v);
   }
   const auto fixedSide = [&](uint32_t v) { return sides[v]; };

   // corners on the cut get one copy per side and a column of corners across the gap between them
   const int rows = (edge > 0) ? std::max(1, static_cast<int>(std::ceil(length / edge - 1e-4f))) : 1;
   std::map<uint32_t, std::vector<uint32_t>> columns;
   const auto column = [&](uint32_t v) -> const std::vector<uint32_t>&
   {
      auto& col = columns[v];
      if (col.empty())
      {
         col.push_back(v);
         for (int k = 1; k <= rows; ++k)
         {
            mesh.positions.push_back(mesh.positions[v]);
            col.push_back(static_cast<uint32_t>(mesh.positions.size() - 1));
         }
         for (int k = 0; k <= rows; ++k)
         {
            mesh.positions[col[k]][axis] = -half + length * static_cast<float>(k) / static_cast<float>(rows);
         }
      }
      return col;
   };
   std::set<std::pair<uint32_t, uint32_t>> lower_cut_edges;
   for (const auto& [corners, s] : pieces)
   {
      for (size_t i = 0; s < 0 && i < corners.size(); ++i)
      {
         const uint32_t v = corners[i], w = corners[(i + 1) % corners.size()];
         if (fixedSide(v) == 0 && fixedSide(w) == 0)
         {
            lower_cut_edges.insert({v, w});
         }
      }
   }
   const size_t first_new = mesh.positions.size();
   PolygonMesh result;
   for (const auto& [corners, s] : pieces)
   {
      std::vector<uint32_t> placed = corners;
      for (size_t i = 0; i < corners.size(); ++i)
      {
         const uint32_t v = corners[i];
         if (fixedSide(v) == 0)
         {
            placed[i] = (s < 0) ? column(v).front() : column(v).back();
         }
      }
      addPolygon(result, placed);
      if (s < 0)
      {
         continue;
      }
      for (size_t i = 0; i < corners.size(); ++i)
      {
         const uint32_t a = corners[i], b = corners[(i + 1) % corners.size()];
         if (fixedSide(a) == 0 && fixedSide(b) == 0 && lower_cut_edges.contains({b, a}))
         {
            const auto& ca = column(a);
            const auto& cb = column(b);
            for (int k = 0; k < rows; ++k)
            {
               result.faces.push_back({{ca[k], cb[k], cb[k + 1], ca[k + 1]}});
            }
         }
      }
   }
   for (uint32_t v = 0; v < first_new; ++v)
   {
      if (fixedSide(v) != 0 && !columns.contains(v))
      {
         mesh.positions[v][axis] += static_cast<float>(fixedSide(v)) * half;
      }
   }
   result.positions = std::move(mesh.positions);
   result.removeUnusedCorners();
   mesh = std::move(result);
}

// Moves every corner inwards so each face next to it moves `distance` along its own normal: the faces' planes are
// solved together in the least-squares sense, so a sharp edge or corner of a box stays sharp on the inner wall, while
// on a smooth surface this is the plain move along the normal.
void offsetFacesInwards(PolygonMesh& mesh, float distance)
{
   std::vector<glm::dmat3> normal_sums(mesh.positions.size(), glm::dmat3(0));
   std::vector<glm::dvec3> targets(mesh.positions.size(), glm::dvec3(0));
   std::vector<int> counts(mesh.positions.size(), 0);
   for (const auto& face : mesh.faces)
   {
      const auto& p = mesh.positions;
      const auto& c = face.corners;
      const glm::dvec3 area = glm::cross(glm::dvec3(p[c[2]] - p[c[0]]), glm::dvec3(p[c[3]] - p[c[1]]));
      if (glm::length(area) == 0)
      {
         continue;
      }
      const glm::dvec3 n = glm::normalize(area);
      for (int k = 0; k < face.cornerCount(); ++k)
      {
         normal_sums[c[k]] += glm::outerProduct(n, n);
         targets[c[k]] -= static_cast<double>(distance) * n;
         ++counts[c[k]];
      }
   }
   for (size_t i = 0; i < mesh.positions.size(); ++i)
   {
      if (counts[i] > 0)
      {
         // a little damping keeps directions no face constrains (along a sharp edge, across a flat face) unmoved
         const glm::dmat3 system = normal_sums[i] + glm::dmat3(1e-6 * counts[i]);
         mesh.positions[i] += glm::vec3(glm::inverse(system) * targets[i]);
      }
   }
}

// Shell: the outside stays, the inside is the same surface moved inwards by the thickness and turned to face in.
// Returns, for every corner of the inner wall, the corner of the outer wall it was moved from.
std::vector<uint32_t> hollow(PolygonMesh& mesh, float thickness)
{
   PolygonMesh inner = mesh;
   offsetFacesInwards(inner, thickness);
   const auto offset = static_cast<uint32_t>(mesh.positions.size());
   mesh.positions.insert(mesh.positions.end(), inner.positions.begin(), inner.positions.end());
   for (const auto& face : inner.faces)
   {
      auto c = cornersOf(face);
      std::ranges::reverse(c);
      for (auto& v : c)
      {
         v += offset;
      }
      addPolygon(mesh, c);
   }
   std::vector<uint32_t> outer(offset);
   for (uint32_t i = 0; i < offset; ++i)
   {
      outer[i] = i;
   }
   return outer;
}

// Walks from a point of the outer wall towards the guessed inner corner and returns where the field turns positive
// again, the shader's inner wall: its tapered or twisted field may put that deeper than the plain thickness.
std::optional<glm::vec3> innerWall(const std::function<float(glm::vec3)>& field, glm::vec3 outer, glm::vec3 guess, float thickness)
{
   const glm::vec3 direction = glm::normalize(guess - outer);
   const float step = thickness / 8;
   float previous = 0.05f * thickness;
   bool inside = false;
   for (float t = previous + step; t < 8 * thickness; t += step)
   {
      const float d = field(outer + t * direction);
      inside = inside || (d < 0);
      if (inside && d >= 0)
      {
         float lo = previous, hi = t;
         for (int i = 0; i < 40; ++i)
         {
            const float mid = 0.5f * (lo + hi);
            (field(outer + mid * direction) < 0 ? lo : hi) = mid;
         }
         return outer + 0.5f * (lo + hi) * direction;
      }
      previous = t;
   }
   return std::nullopt;
}

// moves a corner along its normal to the nearest place where the field changes sign, within `reach`
std::optional<glm::vec3> snapToZero(const std::function<float(glm::vec3)>& field, glm::vec3 p, glm::vec3 n, float reach)
{
   const float d0 = field(p);
   if (d0 == 0)
   {
      return p;
   }
   constexpr int steps = 24;
   for (int k = 1; k <= steps; ++k)
   {
      for (const float direction : {1.f, -1.f})
      {
         const float t = direction * reach * static_cast<float>(k) / steps;
         const float d = field(p + t * n);
         if ((d0 < 0) != (d < 0))
         {
            float lo = t - direction * reach / steps, hi = t;
            for (int i = 0; i < 40; ++i)
            {
               const float mid = 0.5f * (lo + hi);
               ((field(p + mid * n) < 0) == (d0 < 0) ? lo : hi) = mid;
            }
            return p + 0.5f * (lo + hi) * n;
         }
      }
   }
   return std::nullopt;
}

std::expected<PolygonMesh, std::string> undeformedMesh(const SceneObject& base, int segments)
{
   auto mesh = profileMesh(base, segments);
   if (mesh || base.shape.type_id != "ellipsoid" || !base.modifiers.empty() || base.shape.values.empty())
   {
      return mesh;
   }
   // no exact ellipsoid mesh yet: a unit cube sphere scaled to the radii is the same surface
   SceneObject sphere;
   sphere.shape.type_id = "sphere";
   sphere.shape.values = {glm::vec3(1, 0, 0), glm::vec3(0), glm::vec3(0)};
   auto unit = profileMesh(sphere, segments);
   if (unit)
   {
      for (auto& p : unit->positions)
      {
         p *= base.shape.values[0];
      }
   }
   return unit;
}

}  // namespace

bool hasDeformingModifiers(const SceneObject& object)
{
   const auto stack = splitStack(object);
   return object.kind == SceneObject::Kind::Shape && stack && !stack->deformers.empty();
}

std::expected<DeformedMesh, std::string>
deformedMesh(const SceneObject& object, float edge, int segments, bool snap, const DistanceOf& field_of)
{
   if (object.kind != SceneObject::Kind::Shape)
   {
      return std::unexpected("Only shapes can be deformed");
   }
   const auto stack = splitStack(object);
   if (!stack)
   {
      return std::unexpected("A deforming modifier sits below a modifier that cannot be mapped");
   }
   SceneObject base = object;
   base.modifiers = stack->below;
   auto mesh = undeformedMesh(base, segments);
   if (!mesh)
   {
      return std::unexpected(mesh.error());
   }
   if (edge > 0)
   {
      // even quads first, so the curving modifiers bend rows of short edges instead of long chords
      *mesh = refineToEdgeLength(*mesh, edge);
   }
   // the undeformed shape's distance, and the distance with the deformers on top, the surface the mesh must follow
   std::optional<Field> shape = base.modifiers.empty() ? shapeField(base) : std::nullopt;
   std::optional<Field> surface;
   if (shape)
   {
      surface = [shape, &stack](glm::vec3 p) { return stackField(*shape, stack->deformers, p); };
   }
   if (field_of)
   {
      SceneObject deformed = base;
      deformed.modifiers.insert(deformed.modifiers.end(), stack->deformers.begin(), stack->deformers.end());
      if (auto below = field_of(base), above = field_of(deformed); below && above)
      {
         shape = std::move(below);
         surface = std::move(above);
      }
   }
   if (snap && shape)
   {
      // the refined corners lie on the coarse mesh's flat faces: put them back on the undeformed surface, which has
      // a single sheet here, so the search may reach far
      glm::vec3 low(FLT_MAX), high(-FLT_MAX);
      for (const auto& p : mesh->positions)
      {
         low = glm::min(low, p);
         high = glm::max(high, p);
      }
      const float reach = 0.25f * glm::distance(low, high);
      const auto normals = vertexNormals(*mesh);
      for (size_t i = 0; i < mesh->positions.size(); ++i)
      {
         if (const auto snapped = snapToZero(*shape, mesh->positions[i], normals[i], reach))
         {
            mesh->positions[i] = *snapped;
         }
      }
   }
   float thinnest_wall = 0;
   std::vector<uint32_t> outer_of_inner;  // the last shell's inner corners (from inner_start on) and their outer corners
   size_t inner_start = 0;
   for (const auto& modifier : stack->deformers)
   {
      const auto& type = modifier.type_id;
      if (type == "elongate")
      {
         const glm::vec3 amount = modifier.values.empty() ? glm::vec3(0) : modifier.values[0];
         for (int axis = 0; axis < 3; ++axis)
         {
            if (amount[axis] > 0)
            {
               stretch(*mesh, axis, amount[axis], edge);
               outer_of_inner.clear();  // corners were renumbered
            }
         }
      }
      else if (type == "taper" || type == "twist" || type == "bend")
      {
         for (auto& p : mesh->positions)
         {
            p = (type == "taper") ? taperForward(modifier, p) : (type == "twist") ? twistForward(modifier, p) : bendForward(modifier, p);
         }
      }
      else if (type == "inflate")
      {
         offsetAlongNormals(*mesh, value(modifier, 0, 1.f));
      }
      else if (type == "shell")
      {
         const float thickness = value(modifier, 0, 1.2f);
         inner_start = mesh->positions.size();
         outer_of_inner = hollow(*mesh, thickness);
         thinnest_wall = (thinnest_wall > 0) ? std::min(thinnest_wall, thickness) : thickness;
      }
   }

   DeformedMesh result;
   if (snap && shape)
   {
      const Field& field = *surface;
      // a wall's two sides are at least its thickness apart: look no farther than most of it, so a corner never
      // jumps to the other side
      float reach = (edge > 0) ? 0.5f * edge : 1.f;
      if (thinnest_wall > 0)
      {
         reach = std::min(reach, 0.75f * thinnest_wall);
      }
      const auto normals = vertexNormals(*mesh);
      const auto unsnapped = mesh->positions;
      for (size_t i = 0; i < mesh->positions.size(); ++i)
      {
         const bool inner = !outer_of_inner.empty() && i >= inner_start && i - inner_start < outer_of_inner.size();
         const auto snapped = inner ? innerWall(field, mesh->positions[outer_of_inner[i - inner_start]], unsnapped[i], thinnest_wall)
                                    : snapToZero(field, unsnapped[i], normals[i], reach);
         if (snapped)
         {
            result.largest_snap = std::max(result.largest_snap, glm::distance(*snapped, mesh->positions[i]));
            mesh->positions[i] = *snapped;
         }
      }
   }
   if (snap && shape)
   {
      // Even quads sag where the deformed surface curves tightly (the tip of a long ellipsoid): cut every edge whose
      // middle lies more than a small part of its length off the surface in two, whole edge rings at a time so
      // quads stay quads, and put the new corners on the surface. A few rounds reach the tightest curves.
      const Field& field = *surface;
      constexpr float allowed_sag = 0.02f;
      for (int round = 0; round < 4; ++round)
      {
         bool any = false;
         const auto& positions = mesh->positions;
         auto refined = refineEdges(
            *mesh,
            [&](uint32_t a, uint32_t b)
            {
               const float length = glm::distance(positions[a], positions[b]);
               const bool sags = std::abs(field(0.5f * (positions[a] + positions[b]))) > allowed_sag * length;
               any = any || sags;
               return sags ? 2 : 1;
            }
         );
         if (!any)
         {
            break;
         }
         const size_t old_count = mesh->positions.size();
         *mesh = std::move(refined);
         const auto normals = vertexNormals(*mesh);
         float reach = 0.5f * (edge > 0 ? edge : 1.f);
         if (thinnest_wall > 0)
         {
            reach = std::min(reach, 0.75f * thinnest_wall);
         }
         for (size_t i = old_count; i < mesh->positions.size(); ++i)
         {
            if (const auto snapped = snapToZero(field, mesh->positions[i], normals[i], reach))
            {
               mesh->positions[i] = *snapped;
            }
         }
      }
   }
   result.mesh = std::move(*mesh);
   return result;
}
