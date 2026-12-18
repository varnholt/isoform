// @node cylinder
// @name Cylinder
// @category Standard Primitives
// @order 40
// @param radius float length 10 min=0 label="Radius"
// @param height float length 20 min=0 label="Height"
// @create radius(radius) height(height)
float sdf(vec3 p)
{
   // pivot at the centre of the base, as in 3ds Max
   vec2 d = vec2(length(p.xy) - radius, abs(p.z - 0.5 * height) - 0.5 * height);
   return min(max(d.x, d.y), 0.0) + length(max(d, 0.0));
}
