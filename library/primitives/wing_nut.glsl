// @node wing_nut
// @name Wing Nut
// @category Fasteners
// @tags butterfly, thumb, finger, hand, tool-less, DIN 315
// @order 2135
// @param size float count 5 choices=M2|M2.5|M3|M4|M5|M6|M8|M10|M12 label="Size"
// @param threaded bool scalar 1 label="Real thread"
// @param clearance float length 0 min=0 max=0.5 step=0.05 label="Print clearance"
float sdf(vec3 p)
{
   // stands on z = 0; src/core/wingnutmesh.cpp builds the same shape
   float hub_radius = 0.5 * metricWingHub(size);
   float hub_height = metricWingBase(size);
   float edge = 0.06 * hub_height;
   float r = length(p.xy);
   float level = abs(p.z - 0.5 * hub_height) - 0.5 * hub_height;
   float body = max(metricIntersect(r - hub_radius, level), 0.7071068 * (r - hub_radius + edge + level));
   // each wing follows a quarter circle that leaves the hub sideways and ends pointing up, in a round tip
   float tip = 0.27 * metricWingHeight(size);
   float start = 0.42 * hub_height;
   float bend = metricWingHeight(size) - tip - start;
   vec2 q = vec2(abs(p.x) - 0.5 * metricWingSpan(size) + tip + bend, p.z - start - bend);
   float along = atan(q.x, -q.y) / 1.57079632679;
   float half_width = mix(0.28 * hub_height, tip, smoothstep(0.35, 1.0, along));
   float outline = q.y > 0.0 ? length(q - vec2(bend, 0.0)) - tip : max(abs(length(q) - bend) - half_width, -q.x);
   float thickness = 0.22 * hub_radius;  // half of the wing's
   float rounding = 0.7 * thickness;
   float wing = length(max(vec2(outline + rounding, abs(p.y) - thickness + rounding), 0.0)) - rounding;
   body = min(body, 0.75 * wing);
   // the bore's chamfer opens upwards without an end, so it stops above the hub, below the wings' tips
   return max(body, -max(metricBore(p, size, hub_height, threaded != 0, clearance), level - edge));
}
