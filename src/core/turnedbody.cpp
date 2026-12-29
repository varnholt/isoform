#include "core/turnedbody.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <glm/geometric.hpp>
#include <glm/mat2x2.hpp>
#include <glm/matrix.hpp>
#include <glm/trigonometric.hpp>
#include <limits>
#include <map>
#include <numbers>
#include <set>
#include <string_view>

namespace
{
float boxDistance(glm::vec2 d)
{
   return std::min(std::max(d.x, d.y), 0.f) + glm::length(glm::max(d, glm::vec2(0.f)));
}

float valueOf(const NodeInstance& node, size_t index)
{
   return (index < node.values.size()) ? node.values[index].x : 0.f;
}

/// \brief the distance of a turned primitive at a distance `q.x` from its z axis and height `q.y`, in its own space,
/// as its shader in library/primitives computes it; nothing for shapes that are not turned about their z axis.
std::optional<float> turnedPrimitive(const NodeInstance& shape, glm::vec2 q)
{
   const auto& type = shape.type_id;
   if (type == "cylinder")
   {
      const float radius = valueOf(shape, 0), height = valueOf(shape, 1);
      return boxDistance({q.x - radius, std::abs(q.y - 0.5f * height) - 0.5f * height});
   }
   if (type == "chamfer_cyl")
   {
      const float radius = valueOf(shape, 0), height = valueOf(shape, 1);
      const float fillet = std::min({valueOf(shape, 2), radius, 0.5f * height});
      return boxDistance({q.x - radius + fillet, std::abs(q.y - 0.5f * height) - 0.5f * height + fillet}) - fillet;
   }
   if (type == "tube")
   {
      const float outer = std::max(valueOf(shape, 0), valueOf(shape, 1)), inner = std::min(valueOf(shape, 0), valueOf(shape, 1));
      const float height = valueOf(shape, 2);
      const float ring = std::abs(q.x - 0.5f * (outer + inner)) - 0.5f * (outer - inner);
      return boxDistance({ring, std::abs(q.y - 0.5f * height) - 0.5f * height});
   }
   if (type == "torus")
   {
      return glm::length(glm::vec2(q.x - valueOf(shape, 0), q.y)) - valueOf(shape, 1);
   }
   if (type == "cone")
   {
      const float radius1 = valueOf(shape, 0), radius2 = valueOf(shape, 1), h = 0.5f * valueOf(shape, 2);
      const glm::vec2 p(q.x, q.y - h);
      const glm::vec2 k1(radius2, h), k2(radius2 - radius1, 2 * h);
      const glm::vec2 ca(p.x - std::min(p.x, (p.y < 0) ? radius1 : radius2), std::abs(p.y) - h);
      const glm::vec2 cb = p - k1 + k2 * std::clamp(glm::dot(k1 - p, k2) / std::max(glm::dot(k2, k2), 1e-9f), 0.f, 1.f);
      const float sign = ((cb.x < 0) && (ca.y < 0)) ? -1.f : 1.f;
      return sign * std::sqrt(std::min(glm::dot(ca, ca), glm::dot(cb, cb)));
   }
   if (type == "sphere")
   {
      const float radius = valueOf(shape, 0), hemisphere = valueOf(shape, 1);
      const float cut = radius * (2 * hemisphere - 1);
      glm::vec2 p = q;
      if (valueOf(shape, 2) != 0)
      {
         p.y += (hemisphere > 0) ? cut : -radius;
      }
      if (hemisphere <= 0)
      {
         return glm::length(p) - radius;
      }
      const float w = std::sqrt(std::max(radius * radius - cut * cut, 0.f));
      const float s = std::max((cut - radius) * p.x * p.x + w * w * (cut + radius - 2 * p.y), cut * p.x - w * p.y);
      return (s < 0) ? (glm::length(p) - radius) : ((p.x < w) ? (cut - p.y) : glm::length(p - glm::vec2(w, cut)));
   }
   if (type == "capsule")
   {
      const float radius = valueOf(shape, 0), height = valueOf(shape, 1);
      const float half_segment = std::max(0.5f * height - radius, 0.f);
      float z = q.y - std::max(0.5f * height, radius);
      z -= std::clamp(z, -half_segment, half_segment);
      return glm::length(glm::vec2(q.x, z)) - radius;
   }
   return std::nullopt;
}

/// \brief combines `b` into `a` like the operation's shader in library/operations; nothing for other operations.
std::optional<float> combine(const NodeInstance& operation, float a, float b)
{
   const std::string_view type = operation.type_id;
   const float radius = std::max(valueOf(operation, 0), 1e-5f);
   const auto smooth = [&](float difference) { return std::max(radius - std::abs(difference), 0.f) / radius; };
   if (type == "union")
   {
      return std::min(a, b);
   }
   if (type == "subtract")
   {
      return std::max(a, -b);
   }
   if (type == "intersect")
   {
      return std::max(a, b);
   }
   if (type == "union_smooth")
   {
      const float h = smooth(a - b);
      return std::min(a, b) - h * h * radius * 0.25f;
   }
   if (type == "subtract_smooth")
   {
      const float h = smooth(a + b);
      return std::max(a, -b) + h * h * radius * 0.25f;
   }
   if (type == "intersect_smooth")
   {
      const float h = smooth(a - b);
      return std::max(a, b) + h * h * radius * 0.25f;
   }
   constexpr float half_root_two = 0.70710678f;
   if (type == "union_chamfer")
   {
      return std::min(std::min(a, b), (a + b - valueOf(operation, 0)) * half_root_two);
   }
   if (type == "subtract_chamfer")
   {
      return std::max(std::max(a, -b), (a - b + valueOf(operation, 0)) * half_root_two);
   }
   if (type == "intersect_chamfer")
   {
      return std::max(std::max(a, b), (a + b + valueOf(operation, 0)) * half_root_two);
   }
   return std::nullopt;
}

bool hasEnabledModifier(const SceneObject& object)
{
   return std::ranges::any_of(object.modifiers, [](const auto& modifier) { return modifier.enabled; });
}

/// \brief the uniform scale of a matrix, or nothing when it stretches one way more than another.
std::optional<float> uniformScale(const glm::mat4& matrix)
{
   const float x = glm::length(glm::vec3(matrix[0])), y = glm::length(glm::vec3(matrix[1])), z = glm::length(glm::vec3(matrix[2]));
   if (!(x > 0) || (std::abs(x - y) > 1e-4f * x) || (std::abs(x - z) > 1e-4f * x))
   {
      return std::nullopt;
   }
   return x;
}

/// \brief true when the map from the lead's space keeps the lead's z axis on the shape's z axis: the shape turns about
/// the same axis (moved along it, turned about it or flipped end to end).
bool sameAxis(const glm::mat4& from_lead, float size)
{
   const glm::vec3 axis = glm::normalize(glm::vec3(from_lead[2]));
   const glm::vec3 origin(from_lead[3]);
   const float slack = 1e-4f * std::max(size, 1.f);
   return (std::abs(axis.x) < 1e-4f) && (std::abs(axis.y) < 1e-4f) && (std::abs(origin.x) < slack) && (std::abs(origin.y) < slack);
}

bool knownOperation(const NodeInstance& operation)
{
   return combine(operation, 0.f, 0.f).has_value();
}

/// \brief the one enabled modifier of a group that repeats its shapes round its z axis (radial symmetry, circular
/// array); nothing when it has none. `other` is set when it has any other enabled modifier.
const NodeInstance* repeatOf(const SceneObject& object, bool& other)
{
   const NodeInstance* repeat = nullptr;
   other = false;
   for (const auto& modifier : object.modifiers)
   {
      if (!modifier.enabled)
      {
         continue;
      }
      if (!repeat && ((modifier.type_id == "radial_symmetry") || (modifier.type_id == "array_circular")))
      {
         repeat = &modifier;
         continue;
      }
      other = true;
   }
   return repeat;
}

/// \brief folds a point of the group's space into the space of the shapes it repeats, as the modifier's shader does.
glm::vec3 unrepeated(const NodeInstance& repeat, glm::vec3 p)
{
   const float sector = 2 * std::numbers::pi_v<float> / std::max(std::floor(valueOf(repeat, 0) + 0.5f), 1.f);
   const float r = glm::length(glm::vec2(p));
   float a = std::atan2(p.y, p.x);
   if (repeat.type_id == "radial_symmetry")
   {
      a -= glm::radians(valueOf(repeat, 1));
      const float shifted = a + 0.5f * sector;
      a = std::abs(shifted - sector * std::floor(shifted / sector) - 0.5f * sector);
      return {r * std::cos(a), r * std::sin(a), p.z};
   }
   a -= sector * std::floor(a / sector + 0.5f);
   return {r * std::cos(a) - valueOf(repeat, 1), r * std::sin(a), p.z};
}

/// \brief the middles, in the group's space, of the copies a repeat makes of a round shape of radius `radius` whose
/// middle is at `centre` in the shapes' space; nothing when a copy would be clipped by the repeat's sector.
std::optional<std::vector<glm::vec2>> repeatedCentres(const NodeInstance* repeat, glm::vec2 centre, float radius)
{
   if (!repeat)
   {
      return std::vector<glm::vec2>{centre};
   }
   const int count = std::max(static_cast<int>(std::floor(valueOf(*repeat, 0) + 0.5f)), 1);
   const float sector = 2 * std::numbers::pi_v<float> / static_cast<float>(count);
   std::vector<float> angles;
   float distance = 0;
   if (repeat->type_id == "radial_symmetry")
   {
      // the shapes' space is the half sector from angle 0 to sector / 2; a shape on either edge is mirrored onto itself
      distance = glm::length(centre);
      const float angle = std::atan2(centre.y, centre.x);
      const float slack = 1e-4f;
      const bool on_first = std::abs(angle) < slack, on_last = std::abs(angle - 0.5f * sector) < slack;
      const float clearance = distance * std::sin(on_first || on_last ? 0.5f * sector : std::min(angle, 0.5f * sector - angle));
      if ((angle < -slack) || (angle > 0.5f * sector + slack) || (clearance < radius))
      {
         return std::nullopt;
      }
      const float rotation = glm::radians(valueOf(*repeat, 1));
      for (int j = 0; j < count; ++j)
      {
         angles.push_back(rotation + j * sector + angle);
         if (!on_first && !on_last)
         {
            angles.push_back(rotation + j * sector - angle);
         }
      }
   }
   else
   {
      const glm::vec2 shifted = centre + glm::vec2(valueOf(*repeat, 1), 0.f);
      distance = glm::length(shifted);
      const float angle = std::atan2(shifted.y, shifted.x);
      if (distance * std::sin(0.5f * sector - std::abs(angle)) < radius)
      {
         return std::nullopt;
      }
      for (int j = 0; j < count; ++j)
      {
         angles.push_back(angle + j * sector);
      }
   }
   std::vector<glm::vec2> centres;
   for (const float angle : angles)
   {
      centres.emplace_back(distance * std::cos(angle), distance * std::sin(angle));
   }
   return centres;
}
}  // namespace

std::optional<TurnedBody::Drill> TurnedBody::drillOf(const Scene& scene, const SceneObject& object, const glm::mat4& lead_world, float size)
{
   if (object.operation.type_id != "subtract")
   {
      return std::nullopt;
   }
   // A cylinder whose axis runs along the lead's axis, in the space `from` maps the lead's space to.
   const auto cylinder = [&](const SceneObject& shape, const glm::mat4& group_world) -> std::optional<Drill::Cylinder>
   {
      if ((shape.kind != SceneObject::Kind::Shape) || hasEnabledModifier(shape) || (shape.shape.type_id != "cylinder"))
      {
         return std::nullopt;
      }
      const glm::mat4 world = scene.worldMatrix(shape.id);
      const auto scale = uniformScale(world);
      const glm::mat4 from_group = glm::inverse(world) * group_world;
      const glm::vec3 axis = glm::normalize(glm::vec3(from_group[2]));
      if (!scale || (std::abs(axis.x) > 1e-4f) || (std::abs(axis.y) > 1e-4f))
      {
         return std::nullopt;
      }
      return Drill::Cylinder{&shape, from_group, *scale};
   };
   Drill drill{&object};
   if (object.kind == SceneObject::Kind::Shape)
   {
      auto found = cylinder(object, lead_world);
      if (!found)
      {
         return std::nullopt;
      }
      drill.cylinders.push_back(*found);
      return drill;
   }
   bool other = false;
   drill.repeat = repeatOf(object, other);
   const glm::mat4 group_world = scene.worldMatrix(object.id);
   drill.from_lead = glm::inverse(group_world) * lead_world;
   if (other || (object.kind != SceneObject::Kind::Group) || (drill.repeat && !sameAxis(drill.from_lead, size)))
   {
      return std::nullopt;
   }
   for (const auto& child : object.children)
   {
      if (!child.visible || !hasVisibleGeometry(child))
      {
         continue;
      }
      auto found = (child.operation.type_id == "union") ? cylinder(child, group_world) : std::nullopt;
      if (!found)
      {
         return std::nullopt;
      }
      drill.cylinders.push_back(*found);
   }
   if (drill.cylinders.empty())
   {
      return std::nullopt;
   }
   return drill;
}

void TurnedBody::fillHoles(float radius)
{
   for (auto& drill : _drills)
   {
      for (auto& cylinder : drill.cylinders)
      {
         cylinder.filled = valueOf(cylinder.shape->shape, 0) * cylinder.scale <= radius;
      }
   }
   const float lead_scale = glm::length(glm::vec3(_world[0]));
   std::vector<Hole> cut;
   for (const auto& hole : _holes)
   {
      (hole.radius * lead_scale <= radius ? _filled : cut).push_back(hole);
   }
   _holes = std::move(cut);
}

bool TurnedBody::inFilledHole(glm::vec3 world, float margin) const
{
   const glm::vec3 local(_to_lead * glm::vec4(world, 1.f));
   const float wide = margin / glm::length(glm::vec3(_world[0]));
   return std::ranges::any_of(
      _filled,
      [&](const Hole& hole)
      {
         return (glm::distance(glm::vec2(local), hole.centre) <= hole.radius + wide) && (local.z >= hole.low - wide) &&
                (local.z <= hole.high + wide);
      }
   );
}

bool TurnedBody::touches(float centre, float radius, float low, float high) const
{
   constexpr int steps = 24;
   for (int i = 0; i <= steps; ++i)
   {
      const float x = std::max(centre - radius + 2 * radius * static_cast<float>(i) / steps, 0.f);
      for (int j = 0; j <= steps; ++j)
      {
         if (distance({x, std::lerp(low, high, static_cast<float>(j) / steps)}) < 0)
         {
            return true;
         }
      }
   }
   return false;
}

float TurnedBody::drillDistance(const Drill& drill, glm::vec3 lead_point) const
{
   glm::vec3 p(drill.from_lead * glm::vec4(lead_point, 1.f));
   if (drill.repeat)
   {
      p = unrepeated(*drill.repeat, p);
   }
   float distance = std::numeric_limits<float>::max();
   for (const auto& cylinder : drill.cylinders)
   {
      if (cylinder.filled)
      {
         continue;
      }
      const glm::vec3 local(cylinder.from_group * glm::vec4(p, 1.f));
      distance = std::min(distance, *turnedPrimitive(cylinder.shape->shape, {glm::length(glm::vec2(local)), local.z}) * cylinder.scale);
   }
   return distance;
}

std::optional<TurnedBody> TurnedBody::of(const Scene& scene, const std::vector<int>& objects, int& skipped)
{
   skipped = 0;
   if (objects.empty())
   {
      return std::nullopt;
   }
   const auto* lead = scene.find(objects.front());
   if (!lead || (lead->kind != SceneObject::Kind::Shape) || hasEnabledModifier(*lead) || !turnedPrimitive(lead->shape, glm::vec2(0.f)))
   {
      return std::nullopt;
   }
   TurnedBody body;
   body._world = scene.worldMatrix(lead->id);
   if (!uniformScale(body._world))
   {
      return std::nullopt;
   }
   body._to_lead = glm::inverse(body._world);
   const float size = glm::length(glm::vec3(body._world[3])) + 1.f;

   // A shape, or a plain group of shapes, that turns about the lead's axis; nothing otherwise.
   const auto member = [&](const auto& self, const SceneObject& object) -> std::optional<Member>
   {
      if (hasEnabledModifier(object) || !knownOperation(object.operation))
      {
         return std::nullopt;
      }
      Member result{&object};
      if (object.kind == SceneObject::Kind::Group)
      {
         for (const auto& child : object.children)
         {
            if (!child.visible || !hasVisibleGeometry(child))
            {
               continue;
            }
            auto inner = self(self, child);
            if (!inner)
            {
               return std::nullopt;
            }
            result.children.push_back(std::move(*inner));
         }
         return result.children.empty() ? std::nullopt : std::optional<Member>(std::move(result));
      }
      if ((object.kind != SceneObject::Kind::Shape) || !turnedPrimitive(object.shape, glm::vec2(0.f)))
      {
         return std::nullopt;
      }
      const glm::mat4 world = scene.worldMatrix(object.id);
      const auto scale = uniformScale(world);
      result.from_lead = glm::inverse(world) * body._world;
      if (!scale || !sameAxis(result.from_lead, size))
      {
         return std::nullopt;
      }
      result.scale = *scale;
      return result;
   };
   for (size_t i = 0; i < objects.size(); ++i)
   {
      const auto* object = scene.find(objects[i]);
      if (!object || !object->visible)
      {
         continue;
      }
      auto found = member(member, *object);
      if (!found)
      {
         if (i == 0)
         {
            return std::nullopt;
         }
         if (auto drill = drillOf(scene, *object, body._world, size))
         {
            body._drills.push_back(std::move(*drill));
         }
         else
         {
            ++skipped;
         }
         continue;
      }
      if (!body._drills.empty())
      {
         // a shape combined after a hole changes what the hole cuts: leave the holes out
         skipped += static_cast<int>(body._drills.size());
         body._drills.clear();
      }
      body._members.push_back(std::move(*found));
   }

   // The holes in the lead's space, every copy on its own.
   const float lead_scale = *uniformScale(body._world);
   for (const auto& drill : body._drills)
   {
      const glm::mat4 to_lead = glm::inverse(drill.from_lead);
      for (const auto& cylinder : drill.cylinders)
      {
         const glm::mat4 to_group = glm::inverse(cylinder.from_group);
         const float height = valueOf(cylinder.shape->shape, 1);
         const glm::vec3 bottom(to_group * glm::vec4(0.f, 0.f, 0.f, 1.f)), top(to_group * glm::vec4(0.f, 0.f, height, 1.f));
         const float group_radius = valueOf(cylinder.shape->shape, 0) * glm::length(glm::vec3(to_group[0]));
         const auto centres = repeatedCentres(drill.repeat, glm::vec2(bottom), group_radius);
         if (!centres)
         {
            // a copy clipped by its sector: leave the holes out
            skipped += static_cast<int>(body._drills.size());
            body._holes.clear();
            body._drills.clear();
            return body;
         }
         for (const auto centre : *centres)
         {
            const glm::vec3 low(to_lead * glm::vec4(centre, bottom.z, 1.f)), high(to_lead * glm::vec4(centre, top.z, 1.f));
            const float radius = valueOf(cylinder.shape->shape, 0) * cylinder.scale / lead_scale;
            if (!body.touches(glm::length(glm::vec2(low)), radius, std::min(low.z, high.z), std::max(low.z, high.z)))
            {
               continue;  // a hole beside the part (bolt pockets of the hub next to the rim) cuts nothing of it
            }
            body._holes.push_back(
               {glm::vec2(low),
                valueOf(cylinder.shape->shape, 0) * cylinder.scale / lead_scale,
                std::min(low.z, high.z),
                std::max(low.z, high.z)}
            );
         }
      }
   }
   return body;
}

float TurnedBody::memberDistance(const Member& member, glm::vec2 radius_height) const
{
   if (!member.children.empty())
   {
      return combined(member.children, radius_height);
   }
   const glm::vec3 local(member.from_lead * glm::vec4(radius_height.x, 0.f, radius_height.y, 1.f));
   return *turnedPrimitive(member.object->shape, {glm::length(glm::vec2(local)), local.z}) * member.scale;
}

float TurnedBody::combined(const std::vector<Member>& members, glm::vec2 radius_height) const
{
   float distance = memberDistance(members.front(), radius_height);
   for (size_t i = 1; i < members.size(); ++i)
   {
      distance = *combine(members[i].object->operation, distance, memberDistance(members[i], radius_height));
   }
   return distance;
}

float TurnedBody::distance(glm::vec2 radius_height) const
{
   return combined(_members, radius_height);
}

float TurnedBody::distanceAt(glm::vec3 world) const
{
   const glm::vec3 local(_to_lead * glm::vec4(world, 1.f));
   float result = distance({glm::length(glm::vec2(local)), local.z});
   for (const auto& drill : _drills)
   {
      result = std::max(result, -drillDistance(drill, local));
   }
   return result;
}

TurnedBody::Outline TurnedBody::outline(glm::vec2 low, glm::vec2 high, float cell) const
{
   // Dual contouring in the plane through the axis. The field is mirrored across the axis, so a part that reaches the
   // axis is one loop round both halves; its right half is the chain from the axis out and back.
   const float margin = 2 * cell;
   const float reach = std::max(high.x, 0.f) + margin;
   const glm::vec2 origin(-reach - 0.5f * cell, low.y - margin);  // half a cell off, so no sample sits on the axis
   const int columns = static_cast<int>(std::ceil(2 * (reach + cell) / cell)) + 1;
   const int rows = static_cast<int>(std::ceil((high.y - low.y + 2 * margin) / cell)) + 1;
   const auto field = [&](glm::vec2 p) { return distance({std::abs(p.x), p.y}); };
   const auto position = [&](int i, int j) { return origin + glm::vec2(i, j) * cell; };

   std::vector<float> values(static_cast<size_t>(columns) * rows);
   const auto value = [&](int i, int j) -> float& { return values[static_cast<size_t>(j) * columns + i]; };
   for (int j = 0; j < rows; ++j)
   {
      for (int i = 0; i < columns; ++i)
      {
         value(i, j) = field(position(i, j));
      }
   }

   // One point per cell the surface passes: the point that best fits the planes through the crossings on its sides
   // (so corners stay sharp), pulled lightly to their middle; their middle when the fit leaves the cell.
   std::map<std::pair<int, int>, uint32_t> cell_point;
   std::vector<glm::vec2> points;
   const auto crossing = [&](glm::vec2 a, float fa, glm::vec2 b)
   {
      float lo = 0, hi = 1;
      for (int step = 0; step < 12; ++step)
      {
         const float middle = 0.5f * (lo + hi);
         ((field(glm::mix(a, b, middle)) < 0) == (fa < 0)) ? lo = middle : hi = middle;
      }
      return glm::mix(a, b, 0.5f * (lo + hi));
   };
   const auto normal = [&](glm::vec2 p)
   {
      const float h = 0.05f * cell;
      const glm::vec2 gradient(
         field(p + glm::vec2(h, 0)) - field(p - glm::vec2(h, 0)), field(p + glm::vec2(0, h)) - field(p - glm::vec2(0, h))
      );
      const float length = glm::length(gradient);
      return (length > 0) ? gradient / length : glm::vec2(0.f);
   };
   const auto pointOf = [&](int i, int j) -> uint32_t
   {
      if (const auto found = cell_point.find({i, j}); found != cell_point.end())
      {
         return found->second;
      }
      const std::array<std::pair<glm::ivec2, glm::ivec2>, 4> sides{{{{0, 0}, {1, 0}}, {{1, 0}, {1, 1}}, {{1, 1}, {0, 1}}, {{0, 1}, {0, 0}}}
      };
      glm::mat2 fit(0.f);
      glm::vec2 target(0.f), middle(0.f);
      int count = 0;
      for (const auto& [from, to] : sides)
      {
         const float fa = value(i + from.x, j + from.y), fb = value(i + to.x, j + to.y);
         if ((fa < 0) == (fb < 0))
         {
            continue;
         }
         const glm::vec2 p = crossing(position(i + from.x, j + from.y), fa, position(i + to.x, j + to.y));
         const glm::vec2 n = normal(p);
         fit += glm::outerProduct(n, n);
         target += n * glm::dot(n, p);
         middle += p;
         ++count;
      }
      middle /= static_cast<float>(std::max(count, 1));
      constexpr float pull = 0.05f;
      fit += glm::mat2(pull);
      target += pull * middle;
      glm::vec2 point = middle;
      if (std::abs(glm::determinant(fit)) > 1e-12f)
      {
         const glm::vec2 solved = glm::inverse(fit) * target;
         const glm::vec2 corner = position(i, j);
         const float slack = 0.25f * cell;
         if ((solved.x >= corner.x - slack) && (solved.x <= corner.x + cell + slack) && (solved.y >= corner.y - slack) &&
             (solved.y <= corner.y + cell + slack))
         {
            point = solved;
         }
      }
      cell_point[{i, j}] = static_cast<uint32_t>(points.size());
      points.push_back(point);
      return static_cast<uint32_t>(points.size() - 1);
   };

   // Each grid side the surface crosses joins the points of the two cells beside it, inside on the left.
   std::multimap<uint32_t, uint32_t> next;
   for (int j = 0; j + 1 < rows; ++j)
   {
      for (int i = 1; i + 1 < columns; ++i)
      {
         const bool lower = value(i, j) < 0, upper = value(i, j + 1) < 0;
         if (lower != upper)
         {
            const uint32_t left = pointOf(i - 1, j), right = pointOf(i, j);
            upper ? next.emplace(left, right) : next.emplace(right, left);
         }
      }
   }
   for (int j = 1; j + 1 < rows; ++j)
   {
      for (int i = 0; i + 1 < columns; ++i)
      {
         const bool first = value(i, j) < 0, second = value(i + 1, j) < 0;
         if (first != second)
         {
            const uint32_t below = pointOf(i, j - 1), above = pointOf(i, j);
            first ? next.emplace(below, above) : next.emplace(above, below);
         }
      }
   }

   Outline result;
   while (!next.empty())
   {
      std::vector<glm::vec2> loop;
      auto step = next.begin();
      const uint32_t start = step->first;
      uint32_t at = start;
      while (true)
      {
         const auto found = next.find(at);
         if (found == next.end())
         {
            break;
         }
         loop.push_back(points[at]);
         at = found->second;
         next.erase(found);
         if (at == start)
         {
            break;
         }
      }
      if (loop.size() < 3)
      {
         continue;
      }
      const auto [lowest, highest] = std::ranges::minmax(loop, {}, [](glm::vec2 p) { return p.x; });
      if (lowest.x > 0)
      {
         result.loops.push_back(std::move(loop));
         continue;
      }
      if (highest.x <= 0)
      {
         continue;  // the mirrored copy of a ring
      }
      // Cut the loop where it crosses the axis; each stretch on the right is a chain from the axis out and back.
      const size_t n = loop.size();
      size_t first = 0;
      while (!((loop[first].x <= 0) && (loop[(first + 1) % n].x > 0)))
      {
         ++first;
      }
      std::vector<glm::vec2> chain;
      for (size_t k = 0; k < n; ++k)
      {
         const glm::vec2 a = loop[(first + k) % n], b = loop[(first + k + 1) % n];
         if ((a.x <= 0) && (b.x > 0))
         {
            chain = {{0.f, glm::mix(a.y, b.y, -a.x / (b.x - a.x))}};
         }
         if (b.x > 0)
         {
            chain.push_back(b);
         }
         else if (a.x > 0)
         {
            chain.emplace_back(0.f, glm::mix(a.y, b.y, a.x / (a.x - b.x)));
            result.chains.push_back(std::move(chain));
            chain.clear();
         }
      }
   }
   return result;
}
