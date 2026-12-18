// @node capsule
// @name Capsule
// @category Basic
// @param radius float length 5 min=0
// @param height float length 20 min=0 label="Total height"
float sdf(vec3 p)
{
   float halfSegment = max(0.5 * height - radius, 0.0);
   p.z -= clamp(p.z, -halfSegment, halfSegment);
   return length(p) - radius;
}
