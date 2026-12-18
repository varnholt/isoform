// @node box
// @name Box
// @category Basic
// @param size vec3 length 20 20 20 min=0
// @param rounding float length 0 min=0
float sdf(vec3 p)
{
   float r = min(rounding, 0.5 * min(size.x, min(size.y, size.z)));
   vec3 q = abs(p) - 0.5 * size + r;
   return length(max(q, 0.0)) + min(max(q.x, max(q.y, q.z)), 0.0) - r;
}
