// @node slice
// @name Slice
// @category Cut
// @icon slice
// @param normal vec3 scalar 0 0 1 label="Plane normal (removed side)"
// @param offset float length 0 label="Plane offset"
float adjust(float d, vec3 p)
{
   // keeps the side the normal points away from; the plane distance is exact,
   // so the intersection stays a lower bound
   vec3 n = normal / max(length(normal), 1e-5);
   return max(d, dot(p, n) - offset);
}
