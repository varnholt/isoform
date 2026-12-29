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
// @param above float length 1 min=0 max=100 label="Above surface"
float sdf(vec3 p)
{
   // a countersunk screw placed on the same point lies flush with the surface
   float m = metricDiameter(size);
   float r = length(p.xy);
   float bottom = -depth - p.z;
   float cone = max(metricIntersect(r - m - gap, max(p.z - above, bottom)), 0.7071068 * (r - m - gap - p.z));
   return min(cone, metricIntersect(r - metricHoleRadius(size, fit), max(p.z - above, bottom)));
}
