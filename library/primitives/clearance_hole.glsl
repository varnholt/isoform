// @node clearance_hole
// @name Clearance Hole
// @category Holes
// @tags through hole, drill, bore, screw hole, ISO 273
// @cutter
// @order 2210
// @param size float count 5 choices=M2|M2.5|M3|M4|M5|M6|M8|M10|M12 label="Size"
// @param fit float count 1 choices=Fine|Medium|Coarse label="Fit"
// @param depth float length 12 min=0.5 max=300 label="Depth"
// @param above float length 5 min=0 max=100 label="Above surface"
// @param hole_width float length 0 min=0 max=300 zero=standard label="Hole width"
float sdf(vec3 p)
{
   // starts at the surface in z = 0 and points down, like the screw that goes into it
   float hole = 0.5 * metricOwn(hole_width, 2.0 * metricHoleRadius(size, fit), 0.1, 300.0);
   return metricIntersect(length(p.xy) - hole, max(p.z - above, -depth - p.z));
}
