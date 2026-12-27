// @node sphere
// @name Sphere
// @category Standard Primitives
// @order 30
// @param radius float length 10 min=0 label="Radius"
// @param hemisphere float scalar 0 min=0 max=0.99 label="Hemisphere"
// @param base_to_pivot bool scalar 0 label="Base to pivot"
// @create radius(radius)

// Hemisphere 0 is the whole sphere, 0.5 cuts it at the equator and keeps the top, as in 3ds Max.
float sphereCut(float radius, float hemisphere)
{
   return radius * (2.0 * hemisphere - 1.0);
}

// the point around the sphere's centre
vec3 sphereCentred(vec3 p, float radius, float hemisphere, int base_to_pivot)
{
   if (base_to_pivot != 0)
   {
      // the lowest point of what is left sits on the pivot
      p.z += (hemisphere > 0.0) ? sphereCut(radius, hemisphere) : -radius;
   }
   return p;
}

float sdf(vec3 p)
{
   float cut = sphereCut(radius, hemisphere);
   p = sphereCentred(p, radius, hemisphere, base_to_pivot);
   if (hemisphere <= 0.0)
   {
      return length(p) - radius;
   }
   // iq's cut sphere, keeping the part above the cut
   float w = sqrt(max(radius * radius - cut * cut, 0.0));
   vec2 q = vec2(length(p.xy), p.z);
   float s = max((cut - radius) * q.x * q.x + w * w * (cut + radius - 2.0 * q.y), cut * q.x - w * q.y);
   return (s < 0.0) ? (length(q) - radius) : ((q.x < w) ? (cut - q.y) : length(q - vec2(w, cut)));
}

// rows round the vertical axis from a magic ring at the bottom to one at the top, as a crocheted ball is worked
SurfaceCoordinates coordinates(vec3 p)
{
   return ballSurfaceCoordinates(sphereCentred(p, radius, hemisphere, base_to_pivot), max(radius, 1.0e-3));
}
