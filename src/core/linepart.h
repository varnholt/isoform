#ifndef LINEPART_H
#define LINEPART_H

#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>
#include <optional>

#include "core/nodetype.h"
#include "core/scene.h"

/// \brief parts that run from one point to another: the rope gets the length for it, the chain the number of links.
namespace linepart
{
/// \brief the sizes of a chain as chain.glsl draws it.
struct ChainSizes
{
   float wire;         //!< diameter, limited so that the links stay open
   float bend;         //!< radius of the wire's middle line at a link's ends
   float straight;     //!< half the length of a link's straight sides
   float pitch;        //!< from one link's middle to the next
   float step_angle;   //!< radians from one link to the next; 0 when straight
   float ring_radius;  //!< of the circle the links' middles lie on when it hangs; 0 when straight
};

/// \param hang_degrees the whole bend, from the first link to the last
ChainSizes chainSizes(int links, float link_length, float link_width, float wire, float hang_degrees);

/// \brief returns true for a rope or a chain.
bool isLine(const NodeType& type);

/// \brief how far the part reaches to the side of its middle line, so that it can lie on a floor.
float halfThickness(const NodeInstance& shape, const NodeType& type);

/// \brief where drawBetween() put a part.
struct Placement
{
   glm::mat4 matrix{1.0f};  //!< from the part's space to that of the two points
   glm::vec3 end{0.0f};     //!< where it really ends: a chain has whole links, and both have a longest length
};

/// \brief gives a rope the length, or a chain the number of links, that reaches from one point to the other, and places it.
/// It starts exactly at the first point. A part that hangs keeps its bend and hangs down between the points.
/// \return nothing when the type is no line, or the points are the same
std::optional<Placement> drawBetween(NodeInstance& shape, const NodeType& type, const glm::vec3& from, const glm::vec3& to);
}  // namespace linepart

#endif  // LINEPART_H
