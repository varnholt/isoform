// @node torus
// @name Torus
// @category Standard Primitives
// @order 60
// @param radius1 float length 10 min=0 label="Radius 1"
// @param radius2 float length 3 min=0 label="Radius 2"
// @create radius(radius1) ring(radius2)
float sdf(vec3 p)
{
   // Radius 1 runs from the centre to the middle of the ring, Radius 2 is the ring's own radius (3ds Max)
   vec2 q = vec2(length(p.xy) - radius1, p.z);
   return length(q) - radius2;
}
