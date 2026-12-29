#ifndef PARTBUILDER_H
#define PARTBUILDER_H

#include <cmath>
#include <cstdint>
#include <glm/glm.hpp>
#include <numbers>
#include <utility>
#include <vector>

#include "core/retopology.h"

using Ring = std::vector<uint32_t>;

/// \brief returns the radius of a hexagon at an angle; its corners lie at multiples of 60 degrees.
float hexagonRadius(float flats, float angle);

struct Thread
{
   float base;
   float ridge;
   float pitch;
   float start;
   int turns;
};

/// \brief puts a part together along its profile, from ring to ring: up the outside, inwards over the top and down an
/// inside wall. Every ring has the same number of vertices, so all faces are quads.
class PartBuilder
{
public:
   explicit PartBuilder(int segments) : _segments(segments)
   {
   }

   /// \brief adds a ring; position gives the point of each vertex by its number.
   template <typename Position>
   Ring placedRing(Position position)
   {
      Ring ring;
      for (int i = 0; i < _segments; ++i)
      {
         ring.push_back(add(position(i)));
      }
      return ring;
   }

   /// \brief adds a ring; radius and height are functions of the angle.
   template <typename Radius, typename Height>
   Ring shapedRing(Radius radius, Height height)
   {
      Ring ring;
      for (int i = 0; i < _segments; ++i)
      {
         const float angle = 2.f * std::numbers::pi_v<float> * static_cast<float>(i) / static_cast<float>(_segments);
         ring.push_back(vertex(radius(angle), angle, height(angle)));
      }
      return ring;
   }

   Ring ring(float radius, float z)
   {
      return shapedRing([radius](float) { return radius; }, [z](float) { return z; });
   }

   Ring hexagon(float flats, float z);

   /// \brief the rim where a hexagon's sides meet a 30 degree chamfer cone that starts at `radius` on the height z;
   /// side is +1 for a top and -1 for a bottom.
   Ring chamferedHexagon(float flats, float radius, float z, float side);

   void start(const Ring& ring)
   {
      _last = ring;
   }

   void to(const Ring& ring)
   {
      bridge(_last, ring);
      _last = ring;
   }

   const Ring& last() const
   {
      return _last;
   }

   float radius(const Ring& ring) const
   {
      return glm::length(glm::vec2(_mesh.positions[ring.front()]));
   }

   /// \brief closes a ring with three patches of a hexagon that meet in the middle.
   void cap(const Ring& rim, bool bottom);

   /// \brief closes a round rim: a ring half way between a circle and a hexagon first, so the quads at the corners of the
   /// patches keep an open angle.
   void roundCap(const Ring& rim, float radius, bool bottom);

   /// \brief closes a ring of a ball around (0, 0, middle) with a cap that follows the ball.
   void domeCap(const Ring& rim, float radius, float middle);

   /// \brief adds a thread. The strips wind up as a helix, so each end is a loop with a step of one turn: its four step
   /// edges make up for the four vertices a turn of the helix has less than a ring.
   /// \param inside true in a bore, where the profile runs from the top down
   void thread(const Thread& thread, bool inside);

   uint32_t add(glm::vec3 position)
   {
      _mesh.positions.push_back(position);
      return static_cast<uint32_t>(_mesh.positions.size() - 1);
   }

   /// \brief adds a quad, counter-clockwise seen from outside unless flipped.
   void face(uint32_t a, uint32_t b, uint32_t c, uint32_t d, bool flipped);

   int segments() const
   {
      return _segments;
   }

   PolygonMesh take()
   {
      return std::move(_mesh);
   }

private:
   uint32_t vertex(float radius, float angle, float z)
   {
      return add({radius * std::cos(angle), radius * std::sin(angle), z});
   }

   static Ring turned(const Ring& ring, int by);

   void bridge(const Ring& from, const Ring& next);

   int _segments;
   PolygonMesh _mesh;
   Ring _last;
};

#endif  // PARTBUILDER_H
