// @node octahedron
// @name Octahedron
// @category Extended Primitives
// @order 110
// @create radius(radius)
// @param radius float length 10 min=0
float sdf(vec3 p)
{
   p = abs(p);
   float m = p.x + p.y + p.z - radius;
   vec3 q;
   if (3.0 * p.x < m) q = p.xyz;
   else if (3.0 * p.y < m) q = p.yzx;
   else if (3.0 * p.z < m) q = p.zxy;
   else return m * 0.57735027;
   float k = clamp(0.5 * (q.z - q.y + radius), 0.0, radius);
   return length(vec3(q.x, q.y - radius + k, q.z - k));
}
