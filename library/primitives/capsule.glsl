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

// Rows go round the length from a magic ring at the bottom to one at the top: the caps are worked like the ends of a
// ball, the middle in even rows.
SurfaceCoordinates coordinates(vec3 p)
{
   float r = max(radius, 1.0e-3);
   float halfSegment = max(0.5 * height - radius, 0.0);
   p.z -= max(0.5 * height, radius);
   float quarter = 0.25 * surface_tau * r;
   float total = 2.0 * quarter + 2.0 * halfSegment;
   float around = surfaceAround(p.xy);
   if (abs(p.z) <= halfSegment)
   {
      return SurfaceCoordinates(0.0, quarter + p.z + halfSegment, total, around, surface_tau * r, 0.0);
   }
   // a cap: the coordinates of a ball, counted from the nearer end
   float side = sign(p.z);
   SurfaceCoordinates cap = ballSurfaceCoordinates(vec3(p.xy, p.z - side * halfSegment), r);
   if (side > 0.0)
   {
      cap.along += 2.0 * halfSegment;
   }
   cap.part_length = total;
   return cap;
}
