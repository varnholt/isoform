// @node cylinder
// @name Cylinder
// @category Basic
// @param radius float length 10 min=0
// @param height float length 20 min=0
// @param rounding float length 0 min=0
float sdf(vec3 p)
{
   float r = min(rounding, min(radius, 0.5 * height));
   vec2 d = vec2(length(p.xy) - radius + r, abs(p.z) - 0.5 * height + r);
   return min(max(d.x, d.y), 0.0) + length(max(d, 0.0)) - r;
}
