// @node tri_prism
// @name Triangular Prism
// @category Prisms
// @param size float length 10 min=0 label="Inner radius"
// @param height float length 10 min=0
float sdf(vec3 p)
{
   vec3 q = abs(p);
   return max(q.z - 0.5 * height, max(q.x * 0.866025 + p.y * 0.5, -p.y) - size * 0.5);
}
