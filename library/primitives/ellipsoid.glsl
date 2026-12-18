// @node ellipsoid
// @name Ellipsoid
// @category More Shapes
// @create radius(radii.x/radii.y) height(radii.z)
// @param radii vec3 length 15 10 7 min=0.001
float sdf(vec3 p)
{
   // iq's bound-corrected ellipsoid approximation
   float k0 = length(p / radii);
   float k1 = length(p / (radii * radii));
   return k0 * (k0 - 1.0) / max(k1, 1e-9);
}
