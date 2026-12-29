#pragma once
#include <expected>
#include <glm/mat4x4.hpp>
#include <glm/vec2.hpp>
#include <optional>
#include <string>
#include <vector>
#include "core/retopology.h"
#include "core/scene.h"

/// \brief A part that is round about one axis: a turned shape (cylinder, rounded cylinder, tube, cone, torus, sphere,
/// capsule) and the shapes combined with it that turn about the same axis, such as a tyre with its opening and
/// grooves cut out. Its surface is one outline in the half plane of distance from the axis and height along it,
/// spun round the axis, so it can be meshed as rings, as an artist models a turned part.
class TurnedBody
{
public:
   /// \brief the turned body of `objects`, combined in the given order (the first is the lead; the others combine
   /// with what comes before them by their own operation). Objects that are not turned about the lead's axis are
   /// left out (`skipped` counts them); nothing when the lead is not a turned shape.
   static std::optional<TurnedBody> of(const Scene& scene, const std::vector<int>& objects, int& skipped);

   /// \brief signed distance in world units from the body's surface at a world point (negative inside).
   float distanceAt(glm::vec3 world) const;

   /// \brief signed distance in world units at a distance from the axis and height along it, in the lead's space.
   float distance(glm::vec2 radius_height) const;

   /// \brief the lead's world matrix: the axis is its local z axis.
   const glm::mat4& world() const
   {
      return _world;
   }

   /// \brief the outline in the lead's space: chains run from the axis out and back to it (solid parts), loops stay
   /// clear of the axis (rings, a tyre). Corners stay sharp. `cell` is the tracing step in the lead's units;
   /// `low` and `high` bound the body in (radius, height).
   struct Outline
   {
      std::vector<std::vector<glm::vec2>> chains;
      std::vector<std::vector<glm::vec2>> loops;
   };
   Outline outline(glm::vec2 low, glm::vec2 high, float cell) const;

private:
   struct Member
   {
      const SceneObject* object = nullptr;  //!< a turned shape, or a group of members
      glm::mat4 from_lead{1.f};             //!< the lead's space to the shape's space
      float scale = 1.f;                    //!< the shape's distances to world units
      std::vector<Member> children;         //!< a group's members, combined in order
   };

   float memberDistance(const Member& member, glm::vec2 radius_height) const;
   float combined(const std::vector<Member>& members, glm::vec2 radius_height) const;

   glm::mat4 _world{1.f};
   glm::mat4 _to_lead{1.f};
   std::vector<Member> _members;
};
