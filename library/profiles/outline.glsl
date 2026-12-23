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

// the bend of an arc from p, leaving along unit tangent t, to q: signed curvature (0 for a straight piece)
float outlineCurvature(vec2 p, vec2 t, vec2 q)
{
   vec2 u = q - p;
   return 2.0 * (t.x * u.y - t.y * u.x) / max(dot(u, u), 1e-12);
}

// one piece from p (leaving along unit tangent t) to q: a line, or a circular arc when it bends. Lowers d to the
// distance of x when closer; flips s when the crossing ray of x meets its chord, and again when x is in its bulge.
// With an anchor (o, from the piece grid) the crossing test runs on the segment from o to x instead of a ray: s then
// starts as the anchor's side.
void outlinePiece(vec2 x, vec2 p, vec2 t, vec2 q, vec3 bound, bool anchored, vec2 o, inout float d, inout float s)
{
   vec2 u = q - p;
   if (dot(u, u) < 1e-12)
   {
      return;
   }
   vec2 w = x - p;
   if (anchored)
   {
      // the chord separates o from x: its ends lie on either side of the line through o and x (an end on the line
      // counts to its left, as in iq's test), and o and x on either side of the chord (x on it counts as right of it,
      // as in the crossing test)
      vec2 e = x - o;
      bool p_left = e.x * (p.y - o.y) >= e.y * (p.x - o.x);
      bool q_left = e.x * (q.y - o.y) >= e.y * (q.x - o.x);
      bool x_left = u.x * w.y > u.y * w.x;
      bool o_left = u.x * (o.y - p.y) > u.y * (o.x - p.x);
      if ((p_left != q_left) && (x_left != o_left))
      {
         s = -s;
      }
   }
   else
   {
      // iq's crossing test on the chord
      bvec3 c = bvec3(x.y >= p.y, x.y < q.y, u.x * w.y > u.y * w.x);
      if (all(c) || all(not(c)))
      {
         s = -s;
      }
   }
   // beyond the circle around the piece and its chord by more than the nearest piece so far: this piece is not nearer,
   // and x is not in its bulge, so the result is exactly the same without measuring it
   if (length(x - bound.xy) - bound.z >= d)
   {
      return;
   }
   vec2 n = vec2(-t.y, t.x);
   float k = outlineCurvature(p, t, q);
   // is x in the arc's wedge (for a line: beside the piece)? The tests are scaled by k so a line needs no centre.
   float from_start = n.y * w.x - n.x * w.y;
   vec2 wu = w - u;
   float to_end = k * (w.x * u.y - w.y * u.x) + (n.x * wu.y - n.y * wu.x);
   bool major = dot(t, u) < 0.0;
   bool within = major ? ((from_start >= 0.0) || (to_end >= 0.0)) : ((from_start >= 0.0) && (to_end >= 0.0));
   // distance to the circle (|x - centre| - radius), written so it stays exact as k goes to 0
   float power = k * dot(w, w) - 2.0 * dot(w, n);
   float to_circle = abs(power) / (1.0 + length(k * w - n));
   d = min(d, within ? to_circle : min(length(w), length(x - q)));
   // inside the circle and on the side of the chord the arc bulges to (the right for k > 0); on the chord counts as
   // right of it, as in the crossing test. A piece bulging less than 1e-4 mm (its sagitta, k |u|^2 / 8) is a line:
   // rounding there would flip far away points.
   bool left = u.x * w.y > u.y * w.x;
   if ((abs(k) * dot(u, u) > 8e-4) && (k * power < 0.0) && (left == (k < 0.0)))
   {
      s = -s;
   }
}

float sdf2d(vec2 p)
{
   if (pointListCount(points) < 3)
   {
      return 1e9;
   }
   // the pieces come built from the points (src/core/outlinecurve.cpp), not built again for every evaluation
   // inside the grid only the pieces listed for x's cell can change the result; outside it every piece is read
   int first;
   vec3 anchor;
   int listed = pointListCell(points, p, first, anchor);
   bool anchored = listed >= 0;
   int n = anchored ? listed : pointListPieceCount(points);
   float d = 1e20;
   float s = anchored ? -anchor.z : 1.0;
   for (int j = 0; j < n; ++j)
   {
      int i = anchored ? pointListCellPiece(first + j) : j;
      vec2 start;
      vec2 tangent;
      vec2 end;
      vec3 bound;
      pointListPiece(points, i, start, tangent, end, bound);
      outlinePiece(p, start, tangent, end, bound, anchored, anchor.xy, d, s);
   }
   return s * d;
}
