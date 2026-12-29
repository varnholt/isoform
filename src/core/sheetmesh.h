#ifndef SHEETMESH_H
#define SHEETMESH_H

#include <functional>
#include <glm/glm.hpp>
#include <optional>
#include <vector>

#include "core/retopology.h"

/// \brief a sheet with rounded corners and drilled holes, rolled out flat: u runs along it, v across (0 is the middle) and
/// w through it, from 0 to the thickness.
struct Sheet
{
   struct Bend
   {
      float from;
      float to;
      float quarters;  //!< how many quarter turns it makes
   };

   float begin = 0.f;
   float end = 0.f;
   float half_width = 0.f;
   float thickness = 0.f;
   float begin_corner = 0.f;  //!< radius of the two corners at `begin`
   float end_corner = 0.f;
   std::vector<float> along;   //!< places of the holes along u; every one is drilled at each place across
   std::vector<float> across;  //!< places of the holes along v
   float hole = 0.f;           //!< radius
   float head = 0.f;           //!< radius of a 90 degree countersink in the face w = thickness; 0: none
   std::vector<Bend> bends;    //!< in the order of u, clear of the holes
};

/// \brief builds a closed mesh out of quads only: a square of quads turns into rings round every hole, and one row of
/// quads runs round the edge. Returns nothing when the holes leave no room for that.
/// \param wanted wanted vertices round a hole; rounded to 8, 16, 24 or 32
/// \param place gives the point in space for (u, v, w)
/// \param mirrored true if `place` turns left into right
std::optional<PolygonMesh>
sheetMesh(const Sheet& sheet, int wanted, const std::function<glm::vec3(const glm::vec3&)>& place, bool mirrored = false);

/// \brief the way a bent sheet or a tube takes, seen from the side: straight pieces and turns.
class SheetPath
{
public:
   SheetPath(glm::vec2 start, glm::vec2 heading) : _end{start, heading}
   {
   }

   SheetPath& straight(float length);

   /// \brief turns by quarters of a circle: to the left with a positive radius, to the right with a negative one.
   SheetPath& turn(float radius, float quarters);

   float length() const
   {
      return _length;
   }

   const std::vector<Sheet::Bend>& bends() const
   {
      return _bends;
   }

   /// \brief returns the point `aside` to the left of the way after `distance`.
   glm::vec2 at(float distance, float aside) const;

private:
   struct Place
   {
      glm::vec2 point;
      glm::vec2 heading;
   };
   struct Piece
   {
      Place start;
      float from;
      float radius;  //!< 0: straight
   };

   static Place moved(const Piece& piece, float distance);

   std::vector<Piece> _pieces;
   std::vector<Sheet::Bend> _bends;
   Place _end;
   float _length = 0.f;
};

#endif  // SHEETMESH_H
