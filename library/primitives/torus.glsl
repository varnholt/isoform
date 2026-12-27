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

// Rows run along the ring, as on a crocheted ear rim, and stack round the tube: the part starts at the tube's inner
// side, facing the hole, climbs over the outside and ends at the inner side again, where a filled ear hides the join.
SurfaceCoordinates coordinates(vec3 p)
{
   float r = max(radius2, 1.0e-3);
   vec2 q = vec2(length(p.xy) - radius1, p.z);
   // round the tube from its inner side
   float tube = fract(atan(q.y, -q.x) / surface_tau) * surface_tau;
   float ring = surface_tau * max(radius1 - r * cos(tube), 1.0e-3);
   return SurfaceCoordinates(0.0, tube * r, surface_tau * r, surfaceAround(p.xy), ring, surface_tau * sin(tube));
}
