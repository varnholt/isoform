// @node star
// @name Star
// @category 2D
// @create radius(radius)
// @param points float count 5 min=3 max=64 label="Points"
// @param radius float length 15 min=0 label="Tip radius"
// @param ratio float scalar 0.45 min=0.05 max=1 label="Inner radius ratio"
float sdf2d(vec2 p)
{
   // After iq's sdStar: fold into half a point's sector (tip on the x axis, inner corner on
   // the sector edge) and measure to the one edge between them. Mirrored copies of that edge
   // are never closer, so the result is exact.
   float n = max(floor(points + 0.5), 3.0);
   float an = 3.14159265359 / n;
   float a = mod(atan(p.y, p.x), 2.0 * an);
   a = an - abs(a - an);
   vec2 q = length(p) * vec2(cos(a), sin(a));
   vec2 tip = vec2(radius, 0.0);
   vec2 e = radius * ratio * vec2(cos(an), sin(an)) - tip;
   vec2 w = q - tip;
   float h = clamp(dot(w, e) / max(dot(e, e), 1e-5), 0.0, 1.0);
   float dist = length(w - e * h);
   // the origin lies on the positive side of the edge, so positive means inside
   return (e.x * w.y - e.y * w.x > 0.0) ? -dist : dist;
}
