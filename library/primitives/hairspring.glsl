// @node hairspring
// @name Hairspring
// @category Turning
// @tags watch, clock, spiral spring, coil, clock spring
// @order 2463
// @create radius(radius)
// @param radius float length 10 min=0.5 label="Outer radius"
// @param inner_radius float length 2 min=0.1 label="Inner radius"
// @param turns float scalar 7 min=1 max=30 label="Turns"
// @param strip float length 0.25 min=0.01 label="Strip thickness"
// @param height float length 1 min=0.05 label="Height"
// @param wind float angle 0 min=-720 max=720 label="Wound by"
// A flat spiral spring. Its outer end is fixed, Wound by turns its inner end. On the axle of a Balance Wheel (Turned by) it
// is wound and let go by the wheel instead of turning as a whole.
float sdf(vec3 p)
{
   // axis Z, standing on z = 0; it runs outwards counterclockwise and its outer end lies on the X axis
   float full = 6.28318530718;
   float r = length(p.xy);
   float inner = min(inner_radius, 0.95 * radius);
   // the angle from the outer end back to the inner one; the inner end turns, the outer one stays
   float sweep = max(full * turns - wind, 0.5 * full);
   float perRadian = (radius - inner) / sweep;
   float a = mod(-atan(p.y, p.x), full);
   // the coil next to the point, by how far back along the spiral it lies
   float back = (radius - r) / perRadian;
   float innermost = max(floor((sweep - a) / full), 0.0);  // points outside the spring or in its hole have a coil next to them too
   float coil = a + full * clamp(floor((back - a) / full + 0.5), 0.0, innermost);
   float slope = sqrt(1.0 + perRadian * perRadian / (inner * inner));
   float d = 1e9;
   for (int i = -1; i <= 1; i++)
   {
      float at = coil + full * float(i);
      if ((at >= 0.0) && (at <= sweep))
      {
         d = min(d, abs(r - (radius - perRadian * at)) / slope);
      }
   }
   // both ends are round
   vec2 last = inner * vec2(cos(sweep), -sin(sweep));
   d = min(d, min(length(p.xy - vec2(radius, 0.0)), length(p.xy - last)));
   vec2 w = vec2(d - 0.5 * strip, abs(p.z - 0.5 * height) - 0.5 * height);
   return min(max(w.x, w.y), 0.0) + length(max(w, 0.0));
}
