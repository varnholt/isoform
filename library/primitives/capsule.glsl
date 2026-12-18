// @node capsule
// @name Capsule
// @category Extended Primitives
// @order 150
// @param radius float length 5 min=0 label="Radius"
// @param height float length 20 min=0 label="Height"
// @create radius(radius) height(height)
float sdf(vec3 p)
{
   // the height is overall, as 3ds Max's "Overall"; pivot at the bottom
   float halfSegment = max(0.5 * height - radius, 0.0);
   p.z -= max(0.5 * height, radius);
   p.z -= clamp(p.z, -halfSegment, halfSegment);
   return length(p) - radius;
}
