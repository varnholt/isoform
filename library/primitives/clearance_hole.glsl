// @node clearance_hole
// @name Clearance Hole
// @category Holes
// @tags through hole, drill, bore, screw hole, ISO 273
// @cutter
// @order 2210
// @param size float count 5 choices=M2|M2.5|M3|M4|M5|M6|M8|M10|M12 label="Size"
// @param fit float count 1 choices=Fine|Medium|Coarse label="Fit"
// @param depth float length 12 min=0.5 max=300 label="Depth"
// @param above float length 1 min=0 max=100 label="Above surface"
float sdf(vec3 p)
{
   // starts at the surface in z = 0 and points down, like the screw that goes into it
   return metricIntersect(length(p.xy) - metricHoleRadius(size, fit), max(p.z - above, -depth - p.z));
}
