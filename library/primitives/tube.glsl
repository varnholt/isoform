// @node tube
// @name Tube
// @category Mechanical
// @param outer_diameter float length 20 min=0.1 label="Outer diameter"
// @param wall float length 2 min=0.05 label="Wall thickness"
// @param tube_length float length 30 min=0 label="Length"
float sdf(vec3 p)
{
   // centred on the origin, axis Z; exact: an annulus extruded along Z (iq)
   float outerRadius = 0.5 * outer_diameter;
   float thickness = min(wall, outerRadius);
   float ring = abs(length(p.xy) - (outerRadius - 0.5 * thickness)) - 0.5 * thickness;
   vec2 w = vec2(ring, abs(p.z) - 0.5 * tube_length);
   return min(max(w.x, w.y), 0.0) + length(max(w, 0.0));
}
