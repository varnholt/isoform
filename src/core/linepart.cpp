#include "core/linepart.h"

#include <algorithm>
#include <cmath>
#include <glm/geometric.hpp>
#include <glm/trigonometric.hpp>
#include <glm/vec2.hpp>
#include <initializer_list>

namespace
{
constexpr float least_bend = 1e-3f;  // radians: below this the part counts as straight, as in the node files

bool hasValues(const NodeType& type, std::initializer_list<const char*> names)
{
   return std::ranges::all_of(names, [&](const char* name) { return type.parameterIndex(name) >= 0; });
}

// a node file of the user's own may replace the built-in one and have other values
bool isRope(const NodeType& type)
{
   return (type.id == "rope") && hasValues(type, {"span", "diameter", "curve"});
}

bool isChain(const NodeType& type)
{
   return (type.id == "chain") && hasValues(type, {"links", "span", "width", "wire", "curve"});
}

float& valueOf(NodeInstance& shape, const NodeType& type, const char* name)
{
   return shape.values[static_cast<std::size_t>(type.parameterIndex(name))].x;
}

float valueOf(const NodeInstance& shape, const NodeType& type, const char* name)
{
   return shape.values[static_cast<std::size_t>(type.parameterIndex(name))].x;
}

const ParameterSpec& specOf(const NodeType& type, const char* name)
{
   return type.parameters[static_cast<std::size_t>(type.parameterIndex(name))];
}

/// \brief sets the rope's length for ends this far apart.
/// \return its end in its own xz plane, whose origin is its middle; the start mirrors it
glm::vec2 fitRope(NodeInstance& shape, const NodeType& type, float distance)
{
   const float hang = glm::radians(valueOf(shape, type, "curve"));
   // the tightest bend of rope.glsl
   const float least_radius = 1.2f * valueOf(shape, type, "diameter");
   float length = (hang > least_bend) ? (0.5f * hang * distance / std::sin(0.5f * hang)) : distance;
   if ((hang > least_bend) && (length < hang * least_radius))
   {
      length = 2.0f * least_radius * std::asin(std::min(0.5f * distance / least_radius, 1.0f));
   }
   const ParameterSpec& spec = specOf(type, "span");
   length = std::clamp(length, spec.min_value, spec.max_value);
   valueOf(shape, type, "span") = length;
   const float bow = std::min(hang, length / least_radius);
   if (bow <= least_bend)
   {
      return {0.5f * length, 0.0f};
   }
   const float radius = length / bow;
   return radius * glm::vec2(std::sin(0.5f * bow), 1.0f - std::cos(0.5f * bow));
}

/// \brief as fitRope(), for the number of a chain's links.
glm::vec2 fitChain(NodeInstance& shape, const NodeType& type, float distance)
{
   const float width = valueOf(shape, type, "width");
   const auto endOf = [&](int links)
   {
      const auto sizes =
         linepart::chainSizes(links, valueOf(shape, type, "span"), width, valueOf(shape, type, "wire"), valueOf(shape, type, "curve"));
      const float half_link = sizes.straight + 0.5f * width;
      const float steps = 0.5f * static_cast<float>(links - 1);
      if (sizes.ring_radius <= 0.0f)
      {
         return glm::vec2(steps * sizes.pitch + half_link, 0.0f);
      }
      const float angle = steps * sizes.step_angle;
      return glm::vec2(
         sizes.ring_radius * std::sin(angle) + half_link * std::cos(angle),
         sizes.ring_radius * (1.0f - std::cos(angle)) + half_link * std::sin(angle)
      );
   };
   int best = 1;
   float least_miss = std::abs(2.0f * endOf(best).x - distance);
   for (int links = 2; links <= static_cast<int>(specOf(type, "links").max_value); ++links)
   {
      if (const float miss = std::abs(2.0f * endOf(links).x - distance); miss < least_miss)
      {
         best = links;
         least_miss = miss;
      }
   }
   valueOf(shape, type, "links") = static_cast<float>(best);
   return endOf(best);
}
}  // namespace

linepart::ChainSizes linepart::chainSizes(int links, float link_length, float link_width, float wire, float hang_degrees)
{
   ChainSizes sizes{};
   sizes.wire = std::min({wire, 0.29f * link_width, 0.2f * link_length});
   sizes.bend = 0.5f * (link_width - sizes.wire);
   sizes.straight = std::max(0.5f * (link_length - link_width), 0.0f);
   sizes.pitch = 2.0f * (sizes.straight + sizes.bend) - 1.02f * sizes.wire;
   const float step_angle = glm::radians(hang_degrees) / static_cast<float>(links);
   if (step_angle > least_bend)
   {
      sizes.step_angle = step_angle;
      sizes.ring_radius = 0.5f * sizes.pitch / std::sin(0.5f * step_angle);
   }
   return sizes;
}

bool linepart::isLine(const NodeType& type)
{
   return isRope(type) || isChain(type);
}

float linepart::halfThickness(const NodeInstance& shape, const NodeType& type)
{
   return 0.5f * (isRope(type) ? valueOf(shape, type, "diameter") : (isChain(type) ? valueOf(shape, type, "width") : 0.0f));
}

std::optional<linepart::Placement>
linepart::drawBetween(NodeInstance& shape, const NodeType& type, const glm::vec3& from, const glm::vec3& to)
{
   constexpr float same_point = 1e-4f;  // mm
   constexpr float upright = 0.999f;    // a line this steep has no up of its own
   const float distance = glm::distance(from, to);
   if (!isLine(type) || !(distance > same_point))
   {
      return std::nullopt;
   }
   const glm::vec2 end = isRope(type) ? fitRope(shape, type, distance) : fitChain(shape, type, distance);
   const glm::vec3 along = (to - from) / distance;
   const glm::vec3 up = (std::abs(along.z) < upright) ? glm::vec3(0.0f, 0.0f, 1.0f) : glm::vec3(0.0f, 1.0f, 0.0f);
   const glm::vec3 side = glm::normalize(glm::cross(up, along));
   const glm::vec3 above = glm::cross(along, side);
   Placement placed;
   placed.matrix = glm::mat4(
      glm::vec4(along, 0.0f), glm::vec4(side, 0.0f), glm::vec4(above, 0.0f), glm::vec4(from + end.x * along - end.y * above, 1.0f)
   );
   placed.end = from + 2.0f * end.x * along;
   return placed;
}
