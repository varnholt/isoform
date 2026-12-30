// @node spring
// @name Spring
// @category Mechanical
// @replaced_by compression_spring
// @create radius(coil_radius)
// @param coil_radius float length 8 min=0.5 label="Coil radius"
// @param wire_diameter float length 1.5 min=0.1 label="Wire diameter"
// @param pitch float length 4 min=0.1 label="Pitch (per turn)"
// @param turns float scalar 5 min=0.5 max=100 label="Turns"
float sdf(vec3 p)
{
   // axis Z, starts at z = 0; ends are ground flat so the spring stands on the bed
   float coilRadius = max(coil_radius, 1e-5);
   float wireRadius = 0.5 * min(wire_diameter, coilRadius);
   float lead = max(pitch, 1e-5) / 6.28318530718;
   float r = length(p.xy);

   // axial offset to the nearest turn at this angle
   float u = p.z / max(pitch, 1e-5) - atan(p.y, p.x) / 6.28318530718;
   float dz = max(pitch, 1e-5) * (u - floor(u + 0.5));

   // cross-section in the plane normal to the wire: the axial offset shrinks by cos(helix angle)
   float c = coilRadius / sqrt(coilRadius * coilRadius + lead * lead);
   float f = length(vec2(r - coilRadius, c * dz)) - wireRadius;

   // dz changes by lead / r per unit of arc, so the gradient is at most
   // c * sqrt(1 + (lead / r)^2), which is <= 1 outside the coil radius and grows towards the axis
   float rr = max(r, 1e-3);
   float lipschitz = max(1.0, c * sqrt(1.0 + lead * lead / (rr * rr)));
   // the coil never comes closer than the cylinder shell, an exact bound that takes over near the axis
   float d = max(f / lipschitz, abs(r - coilRadius) - wireRadius);

   float height = max(pitch, 1e-5) * turns;
   return max(d, abs(p.z - 0.5 * height) - 0.5 * height);
}
