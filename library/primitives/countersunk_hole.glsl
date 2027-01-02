// @node countersunk_hole
// @name Countersunk Hole
// @category Holes
// @tags countersink, flat head, flush, cone, ISO 10642, DIN 7991
// @cutter
// @order 2230
// @param size float count 5 choices=M2|M2.5|M3|M4|M5|M6|M8|M10|M12 label="Size"
// @param fit float count 1 choices=Fine|Medium|Coarse label="Fit"
// @param depth float length 12 min=0.5 max=300 label="Depth"
// @param gap float length 0.1 min=0 max=1 step=0.05 label="Head gap"
// @param above float length 5 min=0 max=100 label="Above surface"
// @param hole_width float length 0 min=0 max=300 zero=standard label="Hole width"
// @param head_width float length 0 min=0 max=300 zero=standard label="Head width"
float sdf(vec3 p)
{
   // a countersunk screw placed on the same point lies flush with the surface
   float hole = 0.5 * metricOwn(hole_width, 2.0 * metricHoleRadius(size, fit), 0.1, 300.0);
   float head = 0.5 * metricOwn(head_width, 2.0 * metricDiameter(size), 2.0 * hole, 300.0) + gap;
   // as on the screw, a short straight rim stands above the cone: its head is a little higher than the cone needs
   float rim = max(metricCountersunkHeight(size) - 0.5 * metricDiameter(size), 0.0);
   float r = length(p.xy);
   float bottom = -depth - p.z;
   float cone = max(metricIntersect(r - head, max(p.z - above, bottom)), 0.7071068 * (r - head - rim - p.z));
   return min(cone, metricIntersect(r - hole, max(p.z - above, bottom)));
}
