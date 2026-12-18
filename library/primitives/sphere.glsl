// @node sphere
// @name Sphere
// @category Basic
// @param radius float length 10 min=0
float sdf(vec3 p)
{
   return length(p) - radius;
}
