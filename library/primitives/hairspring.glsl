// @node hairspring
// @name Hairspring
// @category Mechanical
// @order 1062
// @create radius(radius)
// @param radius float length 26 min=1 label="Outer radius"
// @param inner_radius float length 5 min=0 label="Inner radius"
// @param turns float scalar 11 min=1 max=60 label="Turns"
// @param strip float length 0.4 min=0.02 label="Strip thickness"
// @param height float length 2.4 min=0.05 label="Strip height"
// A flat spiral of thin strip, as in a watch, a clock or a tape measure. Stands on z = 0.
float sdf(vec3 p)
{
   float r = length(p.xy);
   float pitch = (radius - inner_radius) / max(turns, 1.0);
   float along = (r - inner_radius) / pitch - atan(p.y, p.x) / 6.28318530718;
   float turn = clamp(floor(along + 0.5), 0.0, floor(turns));
   float middle = inner_radius + pitch * (turn + atan(p.y, p.x) / 6.28318530718);
   float lead = pitch / (6.28318530718 * max(r, 0.5 * pitch));
   vec2 w = vec2(abs(r - middle) / sqrt(1.0 + lead * lead) - 0.5 * strip, abs(p.z - 0.5 * height) - 0.5 * height);
   return min(max(w.x, w.y), 0.0) + length(max(w, 0.0));
}
