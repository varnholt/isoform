#ifdef SHADERTOY_EXPORT
// the bend of an arc from p, leaving along unit tangent t, to q: signed curvature (0 for a straight piece)
float outlineCurvature(vec2 p, vec2 t, vec2 q)
{
   vec2 u = q - p;
   return 2.0 * (t.x * u.y - t.y * u.x) / max(dot(u, u), 1e-12);
}

// one piece from p (leaving along unit tangent t) to q: a line, or a circular arc with the bend k. Lowers d to the
// distance of x when closer; flips s when the crossing ray of x meets its chord, and again when x is in its bulge.
void outlinePiece(vec2 x, vec2 p, vec2 t, vec2 q, float k, inout float d, inout float s)
{
   vec2 u = q - p;
   vec2 w = x - p;
   vec2 wu = w - u;
   vec2 n = vec2(-t.y, t.x);
   // iq's crossing test on the chord: all three alike
   bool left = u.x * w.y > u.y * w.x;
   bool before_end = x.y < q.y;
   bool crosses = ((x.y >= p.y) == before_end) && (before_end == left);
   // is x in the arc's wedge (for a line: beside the piece)? The tests are scaled by k so a line needs no centre.
   bool past_start = n.y * w.x - n.x * w.y >= 0.0;
   bool before_wedge_end = k * (w.x * u.y - w.y * u.x) + (n.x * wu.y - n.y * wu.x) >= 0.0;
   bool major = dot(t, u) < 0.0;
   bool within = major ? (past_start || before_wedge_end) : (past_start && before_wedge_end);
   // distance to the circle (|x - centre| - radius), written so it stays exact as k goes to 0
   float power = k * dot(w, w) - 2.0 * dot(w, n);
   d = min(d, within ? (abs(power) / (1.0 + length(k * w - n))) : min(length(w), length(wu)));
   // Inside the circle and on the side of the chord the arc bulges to (the right for k > 0). A piece bulging less than
   // 1e-4 mm (its sagitta, k |u|^2 / 8) is a line: rounding there would flip far away points.
   bool in_bulge = (abs(k) * dot(u, u) > 8e-4) && (k * power < 0.0) && (left == (k < 0.0));
   s = (crosses != in_bulge) ? -s : s;
}

int pointListCount(int list)
{
   return int(outline_rows[list].x + 0.5);
}

// the signed distance from x to a list's pieces (negative inside): lines and arcs, so the nearest piece gives it
// exactly; inside by crossings. A row holds the number of points and of pieces, then come two rows for each piece: its
// start and tangent, its end and bend. Reading whole rows matters: Direct3D takes several times as long to build a
// program that picks its numbers out one by one.
float pointListDistance(int list, vec2 x)
{
   int pieces = int(outline_rows[list].y + 0.5);
   float d = 1e20;
   float s = 1.0;
   for (int j = 0; j < pieces; ++j)
   {
      vec4 from = outline_rows[list + 1 + 2 * j];
      vec4 to = outline_rows[list + 2 + 2 * j];
      outlinePiece(x, from.xy, from.zw, to.xy, to.z, d, s);
   }
   return s * d;
}
#else
int pointListPieceCount(int list)
{
   return int(SOURCE[int(SOURCE[list + 1] + 0.5)] + 0.5);
}

void pointListPiece(int list, int i, out vec2 start, out vec2 tangent, out vec2 end, out vec3 bound)
{
   int k = int(SOURCE[list + 1] + 0.5) + 2 + 9 * i;
   start = vec2(SOURCE[k], SOURCE[k + 1]);
   tangent = vec2(SOURCE[k + 2], SOURCE[k + 3]);
   end = vec2(SOURCE[k + 4], SOURCE[k + 5]);
   bound = vec3(SOURCE[k + 6], SOURCE[k + 7], SOURCE[k + 8]);
}

// the pieces to read for x (outlinecurve::pieceGrid): returns how many and sets where their indices start, and the
// cell's anchor (x, y, and 1 inside the chords or -1 outside), or returns -1 when x is outside the grid or in a cell
// that reads every piece
int pointListCell(int list, vec2 x, out int first, out vec3 anchor)
{
   int g = int(SOURCE[int(SOURCE[list + 1] + 0.5) + 1] + 0.5);
   first = 0;
   anchor = vec3(0.0);
   int columns = int(SOURCE[g + 3] + 0.5);
   vec2 c = floor((x - vec2(SOURCE[g], SOURCE[g + 1])) * SOURCE[g + 2]);
   if ((columns == 0) || (c.x < 0.0) || (c.y < 0.0) || (c.x >= float(columns)) || (c.y >= SOURCE[g + 4]))
   {
      return -1;
   }
   int cell = g + 5 + 5 * (int(c.y) * columns + int(c.x));
   if (SOURCE[cell + 1] < 0.0)
   {
      return -1;
   }
   first = int(SOURCE[cell] + 0.5);
   anchor = vec3(SOURCE[cell + 2], SOURCE[cell + 3], SOURCE[cell + 4]);
   return int(SOURCE[cell + 1] + 0.5);
}

int pointListCellPiece(int k)
{
   return int(SOURCE[k] + 0.5);
}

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

// the signed distance from x to a list's pieces (negative inside): lines and arcs, so the nearest piece gives it
// exactly; inside by crossings, so several closed loops (the letters of a text, with their holes) work alike
float pointListDistance(int list, vec2 x)
{
   // inside the grid only the pieces listed for x's cell can change the result; outside it every piece is read
   int first;
   vec3 anchor;
   int listed = pointListCell(list, x, first, anchor);
   bool anchored = listed >= 0;
   int n = anchored ? listed : pointListPieceCount(list);
   float d = 1e20;
   float s = anchored ? -anchor.z : 1.0;
   for (int j = 0; j < n; ++j)
   {
      int i = anchored ? pointListCellPiece(first + j) : j;
      vec2 start;
      vec2 tangent;
      vec2 end;
      vec3 bound;
      pointListPiece(list, i, start, tangent, end, bound);
      outlinePiece(x, start, tangent, end, bound, anchored, anchor.xy, d, s);
   }
   return s * d;
}

#endif
