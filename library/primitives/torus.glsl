// @node torus
// @name Torus
// @category Basic
// @param major_radius float length 10 min=0 label="Ring radius"
// @param minor_radius float length 3 min=0 label="Tube radius"
float sdf(vec3 p)
{
   vec2 q = vec2(length(p.xy) - major_radius, p.z);
   return length(q) - minor_radius;
}
