// @node gusset_plate
// @name Gusset Plate
// @category Structure
// @tags stiffener, corner plate, triangle, rib, weld, brace, reinforcement
// @retired
// @order 2725
// @param leg_a float length 50 min=4 max=1000 label="Leg A"
// @param leg_b float length 50 min=4 max=1000 label="Leg B"
// @param thickness float length 4 min=0.3 max=100 label="Thickness"
// @param end float length 8 min=0 max=200 label="End width"
// @param notch float length 6 min=0 max=200 label="Corner notch"
// @param hole float length 14 min=0.5 max=500 label="Hole"
float sdf(vec3 p)
{
   // lies on z = 0 with its square corner at the origin; the notch leaves room for a weld
   float least = min(leg_a, leg_b);
   float e = clamp(end, 0.02 * least, 0.4 * least);
   float n = clamp(notch, 0.02 * least, 0.3 * least);
   float middle = 0.5 * (leg_a + leg_b - length(vec2(leg_a, leg_b)));
   float r = clamp(0.5 * hole, 0.1 * middle, 0.6 * middle);
   vec2 q = vec2(p.x, p.y);
   vec4 s = machineFrom(q, vec2(n, 0.0));
   s = machineTo(s, q, vec2(leg_a, 0.0));
   s = machineTo(s, q, vec2(leg_a, e));
   s = machineTo(s, q, vec2(e, leg_b));
   s = machineTo(s, q, vec2(0.0, leg_b));
   s = machineTo(s, q, vec2(0.0, n));
   s = machineTo(s, q, vec2(n, 0.0));
   float d = max(machineDistance(s), r - length(q - middle));
   return metricIntersect(d, abs(p.z - 0.5 * thickness) - 0.5 * thickness);
}
