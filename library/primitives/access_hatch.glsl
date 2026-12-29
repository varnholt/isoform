// @node access_hatch
// @name Access Hatch
// @category Panels
// @tags door, cover, panel, sci-fi, service, lid, latch, greeble, maintenance
// @order 2920
// @param width float length 100 min=5 max=2000 label="Width"
// @param depth float length 75 min=5 max=2000 label="Depth"
// @param thickness float length 6 min=0.3 max=200 label="Thickness"
// @param frame float length 9 min=0.5 max=200 label="Frame"
// @param corner float length 14 min=0 max=500 label="Corner radius"
// @param screws float count 1 choices=Plain|Screws label="Frame screws"
float sdf(vec3 p)
{
   // lies on z = 0: a frame and a lid with a groove between them, two hinge barrels on the left, a latch on the right
   vec2 half_size = 0.5 * vec2(width, depth);
   float least = min(half_size.x, half_size.y);
   float f = min(frame, 0.35 * least);
   float gap = 0.15 * f;
   float edge = 0.12 * min(thickness, f);
   float inset = f + gap + edge;
   float radius = clamp(corner, 1.15 * inset, 0.9 * least);
   float ground = 0.35 * thickness;
   float top = thickness;
   vec2 q = vec2(machineRectangle(vec2(p.x, p.y), half_size, radius), p.z);
   vec4 s = machineFrom(q, vec2(-1e4, 0.0));
   s = machineTo(s, q, vec2(0.0, 0.0));
   s = machineTo(s, q, vec2(0.0, top - edge));
   s = machineTo(s, q, vec2(-edge, top));
   s = machineTo(s, q, vec2(edge - f, top));
   s = machineTo(s, q, vec2(-f, top - edge));
   s = machineTo(s, q, vec2(-f, ground));
   s = machineTo(s, q, vec2(-f - gap, ground));
   s = machineTo(s, q, vec2(-f - gap, top - edge));
   s = machineTo(s, q, vec2(-inset, top));
   s = machineTo(s, q, vec2(-1e4, top));
   s = machineTo(s, q, vec2(-1e4, 0.0));
   float d = machineDistance(s);
   vec2 a = abs(vec2(p.x, p.y));
   if (screws > 0.5)
   {
      float head = 0.24 * f;
      float bevel = 0.3 * head;
      vec2 place = half_size - radius + (radius - 0.5 * f) * 0.70710678;
      vec2 c = a - place;
      vec2 e = a - vec2(half_size.x - 0.5 * f, 0.0);
      vec2 g = a - vec2(0.0, half_size.y - 0.5 * f);
      if (dot(e, e) < dot(c, c)) c = e;
      if (dot(g, g) < dot(c, c)) c = g;
      d = min(d, machineStud(vec3(c.x, c.y, p.z), head, top - bevel, top + 1.6 * bevel, bevel));
   }
   float barrel = 0.3 * f;
   float side = half_size.y - 0.5 * radius;
   float r = length(vec2(p.x + half_size.x - f - 0.5 * gap, p.z - top)) - barrel;
   float along = abs(a.y - 0.5 * side) - 0.2 * side;
   d = min(d, max(metricIntersect(r, along), 0.7071068 * (r + along + 0.2 * barrel)));
   float latch = min(0.7 * f, 0.25 * (half_size.x - inset));
   float latch_edge = 0.12 * latch;
   float latch_top = top + 0.3 * latch;
   vec3 l = vec3(p.x - half_size.x + inset + 1.6 * latch, p.y, p.z);
   d = min(d, machineStud(l, latch, top - latch_edge, latch_top, latch_edge));
   float grip = machineRectangle(vec2(l.x, l.y), vec2(0.16, 0.72) * latch, 0.0);
   return min(d, metricIntersect(grip, abs(l.z - latch_top - 0.125 * latch) - 0.225 * latch));
}
