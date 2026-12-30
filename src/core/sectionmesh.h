#ifndef SECTIONMESH_H
#define SECTIONMESH_H

#include <array>
#include <glm/glm.hpp>
#include <vector>

#include "core/retopology.h"

/// \brief a flat shape put together out of quads, to be pulled up into a beam or a plate. Quads that share corners join up by
/// themselves, so a symmetric shape needs only one of its halves or quarters.
class SectionMesh
{
public:
   using Points = std::vector<glm::vec2>;

   /// \brief fills the space between two rows with as many points each.
   void between(const Points& from, const Points& to, int rows = 1);

   /// \brief adds the mirror image across x = 0.
   void mirrorX();

   /// \brief adds the mirror image across y = 0.
   void mirrorY();

   /// \brief adds the mirror image across x = y.
   void mirrorDiagonal();

   void add(const SectionMesh& other, glm::vec2 offset);

   /// \brief returns the closed body between z = 0 and z = height, with this many rows of quads on its sides.
   PolygonMesh extruded(float height, int rows) const;

private:
   using Quad = std::array<glm::vec2, 4>;

   template <typename Mirror>
   void addMirrored(Mirror mirror);

   std::vector<Quad> _quads;
};

/// \brief returns `count` + 1 evenly spaced points.
SectionMesh::Points lineOf(glm::vec2 from, glm::vec2 to, int count);

/// \brief returns `count` + 1 points on an arc.
SectionMesh::Points arcOf(glm::vec2 centre, float radius, float from, float to, int count);

/// \brief adds a row that begins where the first one ends.
void append(SectionMesh::Points& points, const SectionMesh::Points& next);

/// \brief a square plate with rounded corners, a round opening in the middle and a screw hole in every corner.
struct HoledSquare
{
   float half;
   float corner;   //!< radius of the rounded corners
   float opening;  //!< radius
   float hole;     //!< radius of the screw holes
   float place;    //!< distance of the screw holes from both middle lines

   /// \param eighth quads on an eighth of the opening
   SectionMesh section(int eighth) const;
};

#endif  // SECTIONMESH_H
