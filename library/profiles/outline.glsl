// @node outline
// @name Outline
// @category 2D
// @param points points length -6 0 0  6 0 0  14 50 8  0 80 14  -14 50 8 label="Points"
// A closed outline through its points, in order; each point may round its corner with a radius. Exact distance:
// iq's sdPolygon (nearest edge, inside by crossing count) with every corner replaced by a circular fillet, whose
// cap (between arc and corner) gets its sign from whether the corner is convex.

// the fillet of the corner between the edges to prev and to next: where it touches them (a, b), its circle
void outlineFillet(vec2 prev, vec2 corner, vec2 next, float radius, out vec2 a, out vec2 b, out vec2 centre, out float r)
{
   vec2 to_prev = prev - corner;
   vec2 to_next = next - corner;
   float prev_length = length(to_prev);
   float next_length = length(to_next);
   vec2 u = to_prev / max(prev_length, 1e-6);
   vec2 v = to_next / max(next_length, 1e-6);
   // half the angle between the edges, without trigonometry
   float cos_angle = clamp(dot(u, v), -1.0, 1.0);
   float half_sin = sqrt(0.5 * (1.0 - cos_angle));
   float half_cos = sqrt(0.5 * (1.0 + cos_angle));
   // how far along each edge the fillet starts; at most half an edge, so neighbouring fillets never overlap
   float along = min(radius * half_cos / max(half_sin, 1e-6), 0.5 * min(prev_length, next_length));
   r = along * half_sin / max(half_cos, 1e-6);
   a = corner + u * along;
   b = corner + v * along;
   vec2 bisector = u + v;
   centre = (r > 1e-6) ? corner + normalize(bisector) * (r / max(half_sin, 1e-6)) : corner;
}

// distance to the fillet arc, or a large value when the nearest point is one of its ends (the edges measure those)
float outlineArcDistance(vec2 p, vec2 a, vec2 b, vec2 centre, float r)
{
   vec2 q = p - centre;
   vec2 qa = a - centre;
   vec2 qb = b - centre;
   float turn = qa.x * qb.y - qa.y * qb.x;
   bool within = ((qa.x * q.y - qa.y * q.x) * turn >= 0.0) && ((q.x * qb.y - q.y * qb.x) * turn >= 0.0);
   return ((r > 1e-6) && within) ? abs(length(q) - r) : 1e20;
}

// true between the fillet arc and its corner, edges included
bool outlineInCornerCap(vec2 p, vec2 a, vec2 corner, vec2 b, vec2 centre, float r)
{
   if ((r <= 1e-6) || (length(p - centre) <= r))
   {
      return false;
   }
   float s1 = (corner.x - a.x) * (p.y - a.y) - (corner.y - a.y) * (p.x - a.x);
   float s2 = (b.x - corner.x) * (p.y - corner.y) - (b.y - corner.y) * (p.x - corner.x);
   float s3 = (a.x - b.x) * (p.y - b.y) - (a.y - b.y) * (p.x - b.x);
   return ((s1 >= 0.0) && (s2 >= 0.0) && (s3 >= 0.0)) || ((s1 <= 0.0) && (s2 <= 0.0) && (s3 <= 0.0));
}

float outlineSegmentDistance(vec2 p, vec2 a, vec2 b)
{
   vec2 pa = p - a;
   vec2 ba = b - a;
   float h = clamp(dot(pa, ba) / max(dot(ba, ba), 1e-12), 0.0, 1.0);
   return length(pa - ba * h);
}

float sdf2d(vec2 p)
{
   int n = pointListCount(points);
   if (n < 3)
   {
      return 1e9;
   }
   vec3 before = pointListPoint(points, n - 2);
   vec3 here = pointListPoint(points, n - 1);
   vec3 after = pointListPoint(points, 0);
   vec2 a;
   vec2 b;
   vec2 centre;
   float r;
   // the last corner's fillet ends where the first edge starts
   outlineFillet(before.xy, here.xy, after.xy, here.z, a, b, centre, r);
   vec2 edge_start = b;
   before = here;
   here = after;
   float d = 1e20;
   float s = 1.0;
   float area = 0.0;      // twice the signed area: positive when the points run counter-clockwise
   float cap_turn = 0.0;  // the turn of the corner whose fillet cap holds p, 0 for none
   for (int i = 0; i < n; ++i)
   {
      after = pointListPoint(points, (i + 1 < n) ? (i + 1) : 0);
      outlineFillet(before.xy, here.xy, after.xy, here.z, a, b, centre, r);
      d = min(d, outlineSegmentDistance(p, edge_start, a));
      d = min(d, outlineArcDistance(p, a, b, centre, r));
      // iq's crossing test on the straight edge from the previous point to this one
      vec2 e = before.xy - here.xy;
      vec2 w = p - here.xy;
      bvec3 c = bvec3(p.y >= here.y, p.y < before.y, e.x * w.y > e.y * w.x);
      if (all(c) || all(not(c)))
      {
         s = -s;
      }
      area += before.x * here.y - here.x * before.y;
      if (outlineInCornerCap(p, a, here.xy, b, centre, r))
      {
         vec2 incoming = here.xy - before.xy;
         vec2 outgoing = after.xy - here.xy;
         cap_turn = incoming.x * outgoing.y - incoming.y * outgoing.x;
      }
      edge_start = b;
      before = here;
      here = after;
   }
   // Between a fillet and its corner the polygon's answer is wrong, and on the corner's edges it is undecided: a
   // convex corner's cap is outside, a concave one's inside. Convex means turning the way the outline runs.
   if (cap_turn != 0.0)
   {
      s = (cap_turn * area > 0.0) ? 1.0 : -1.0;
   }
   return s * d;
}
