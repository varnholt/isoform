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
// builds the same pieces for the editor and the checks.

// the bend of an arc from p, leaving along unit tangent t, to q: signed curvature (0 for a straight piece)
float outlineCurvature(vec2 p, vec2 t, vec2 q)
{
   vec2 u = q - p;
   return 2.0 * (t.x * u.y - t.y * u.x) / max(dot(u, u), 1e-12);
}

// where the corner's arc touches the edges to prev (a) and to next (b)
void outlineFillet(vec2 prev, vec2 corner, vec2 next, float radius, out vec2 a, out vec2 b)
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
   // how far along each edge the arc starts; at most half an edge, so neighbouring arcs never overlap
   float along = min(radius * half_cos / max(half_sin, 1e-6), 0.5 * min(prev_length, next_length));
   a = corner + u * along;
   b = corner + v * along;
}

// where the outline reaches a point (a, along ta) and leaves it (b, along tb); a = b unless the corner is rounded
void outlineAnchors(vec3 prev, vec3 here, vec3 next, out vec2 a, out vec2 ta, out vec2 b, out vec2 tb)
{
   vec2 e0 = here.xy - prev.xy;
   vec2 e1 = next.xy - here.xy;
   float l0 = max(length(e0), 1e-6);
   float l1 = max(length(e1), 1e-6);
   if (here.z < 0.0)
   {
      // the tangent of the circle through the three points (exact for even spacing, close otherwise)
      vec2 t = e0 * (l1 / l0) + e1 * (l0 / l1);
      t = (dot(t, t) > 1e-12) ? normalize(t) : e1 / l1;
      a = here.xy;
      b = here.xy;
      ta = t;
      tb = t;
      return;
   }
   outlineFillet(prev.xy, here.xy, next.xy, here.z, a, b);
   ta = e0 / l0;
   tb = e1 / l1;
}

// the joint of the biarc from p0 (along t0) to p1 (along t1), both arcs as long a tangent d, and the tangent there
void outlineBiarc(vec2 p0, vec2 t0, vec2 p1, vec2 t1, out vec2 joint, out vec2 joint_tangent)
{
   vec2 v = p1 - p0;
   float vv = dot(v, v);
   float vt = dot(v, t0 + t1);
   // |v - d (t0 + t1)| = 2 d, the root that stays stable as the tangents line up; capped where they turn back
   float root = sqrt(max(vt * vt + 2.0 * (1.0 - dot(t0, t1)) * vv, 0.0));
   float d = min(vv / max(vt + root, 1e-9), 4.0 * sqrt(vv));
   joint = 0.5 * (p0 + d * t0 + p1 - d * t1);
   // the second arc ends along t1, so it starts along t1 mirrored on its chord
   vec2 chord = p1 - joint;
   float chord_length = length(chord);
   vec2 w = (chord_length > 1e-9) ? chord / chord_length : t1;
   joint_tangent = 2.0 * dot(t1, w) * w - t1;
}

// one piece from p (leaving along unit tangent t) to q: a line, or a circular arc when it bends. Lowers d to the
// distance of x when closer; flips s when the crossing ray of x meets its chord, and again when x is in its bulge.
void outlinePiece(vec2 x, vec2 p, vec2 t, vec2 q, inout float d, inout float s)
{
   vec2 u = q - p;
   if (dot(u, u) < 1e-12)
   {
      return;
   }
   vec2 w = x - p;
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
   // iq's crossing test on the chord
   bvec3 c = bvec3(x.y >= p.y, x.y < q.y, u.x * w.y > u.y * w.x);
   if (all(c) || all(not(c)))
   {
      s = -s;
   }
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
   int n = pointListCount(points);
   if (n < 3)
   {
      return 1e9;
   }
   vec3 before = pointListPoint(points, n - 1);
   vec3 here = pointListPoint(points, 0);
   vec3 after = pointListPoint(points, 1);
   vec2 a;
   vec2 ta;
   vec2 b;
   vec2 tb;
   outlineAnchors(before, here, after, a, ta, b, tb);
   // where the edge leaving the current point starts
   vec2 out_point = b;
   vec2 out_tangent = tb;
   float d = 1e20;
   float s = 1.0;
   for (int i = 0; i < n; ++i)
   {
      before = here;
      here = after;
      after = pointListPoint(points, (i + 2) % n);
      outlineAnchors(before, here, after, a, ta, b, tb);
      // the edge into the next point (a biarc; two straight halves when both ends follow the chord), then its arc
      vec2 joint;
      vec2 joint_tangent;
      outlineBiarc(out_point, out_tangent, a, ta, joint, joint_tangent);
      outlinePiece(p, out_point, out_tangent, joint, d, s);
      outlinePiece(p, joint, joint_tangent, a, d, s);
      outlinePiece(p, a, ta, b, d, s);
      out_point = b;
      out_tangent = tb;
   }
   return s * d;
}
