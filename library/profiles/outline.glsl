// @node outline
// @name Outline
// @category 2D
// @param points points length -6 0 0  6 0 0  14 50 -1  0 80 -1  -14 50 -1 label="Points"
// A closed outline through its points, in order. Each point is [x, y, rounding]:
//   rounding -1 (any negative): smooth. The outline passes through the point without a corner, so a run of smooth
//                points reads as one smooth curve (circular arcs whose tangents match at every point).
//   rounding 0:  a sharp corner.
//   rounding r:  the corner rounded with an arc of radius r. The arc lies inside the corner, so it does not reach the
//                point; a very large r gives the largest arc that fits (it starts at most halfway along each edge).
// Between two corners the outline is straight. Next to a smooth point it bends as a biarc (two circular arcs) that
// leaves each end along its tangent; a smooth point's tangent is the one of the circle through it and its neighbours.
// Lines and arcs only, so the distance is exact: the nearest piece gives it. Inside is iq's crossing test on the
// polygon of piece ends, flipped inside each arc's bulge (between the arc and its chord). src/core/outlinecurve.cpp
// builds the pieces from the points, each with a circle around it that lets far pieces be skipped, and a grid that
// lists per cell the only pieces that matter there; inside the grid the crossing test runs from the cell's anchor, a
// point whose side is known, so pieces far from the cell need not be read.

float sdf2d(vec2 p)
{
   if (pointListCount(points) < 3)
   {
      return 1e9;
   }
   // the pieces come built from the points (src/core/outlinecurve.cpp), not built again for every evaluation
   return pointListDistance(points, p);
}
