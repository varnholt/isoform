// @node recessed_handle
// @name Recessed Handle
// @category Panels
// @tags flush pull, grab, cup, flight case, drawer, door, greeble
// @order 2930
// @param width float length 100 min=10 max=1000 label="Width"
// @param depth float length 56 min=10 max=1000 label="Depth"
// @param recess float length 20 min=1 max=300 label="Recess"
// @param frame float length 9 min=0.5 max=200 label="Frame"
// @param bar float length 9 min=0.5 max=100 label="Bar diameter"
float sdf(vec3 p)
{
   // the panel's front is z = 0: the frame lies on it, the cup is behind, a round bar crosses it along x
   vec2 half_size = 0.5 * vec2(width, depth);
   float least = min(half_size.x, half_size.y);
   float f = min(frame, 0.4 * least);
   float plate = 0.25 * f;
   float edge = 0.4 * plate;
   float wall = 0.2 * f;
   float inner = 0.35 * least;
   vec2 open = half_size - f;
   float slope = min(0.25 * inner, 0.3 * recess);
   // the frame, the cup's wall and the well all keep the same distance lines round the opening
   vec2 q = vec2(machineRectangle(p.xy, open, inner), p.z);
   float far = 4.0 * max(half_size.x, half_size.y);
   vec4 s = machineFrom(q, vec2(-far, -recess - wall));
   s = machineTo(s, q, vec2(wall - slope, -recess - wall));
   s = machineTo(s, q, vec2(wall, slope - recess - wall));
   s = machineTo(s, q, vec2(wall, 0.0));
   s = machineTo(s, q, vec2(f, 0.0));
   s = machineTo(s, q, vec2(f, plate - edge));
   s = machineTo(s, q, vec2(f - edge, plate));
   s = machineTo(s, q, vec2(0.0, plate));
   s = machineTo(s, q, vec2(0.0, slope - recess));
   s = machineTo(s, q, vec2(-slope, -recess));
   s = machineTo(s, q, vec2(-far, -recess));
   s = machineTo(s, q, vec2(-far, -recess - wall));
   float grip = min(0.5 * bar, min(0.3 * open.y, 0.35 * recess));
   float rod = metricIntersect(length(vec2(p.y, p.z + grip)) - grip, abs(p.x) - open.x - 0.5 * wall);
   return min(machineDistance(s), rod);
}
