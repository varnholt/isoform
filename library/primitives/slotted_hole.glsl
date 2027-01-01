// @node slotted_hole
// @name Slotted Hole
// @category Holes
// @tags slot, long hole, adjustable, oblong
// @cutter
// @order 2260
// @param size float count 5 choices=M2|M2.5|M3|M4|M5|M6|M8|M10|M12 label="Size"
// @param fit float count 1 choices=Fine|Medium|Coarse label="Fit"
// @param travel float length 10 min=0 max=300 label="Travel"
// @param depth float length 12 min=0.5 max=300 label="Depth"
// @param above float length 5 min=0 max=100 label="Above surface"
// @param hole_width float length 0 min=0 max=300 zero=standard label="Hole width"
float sdf(vec3 p)
{
   // the screw can move by the travel along x
   vec2 q = vec2(max(abs(p.x) - 0.5 * travel, 0.0), p.y);
   float hole = 0.5 * metricOwn(hole_width, 2.0 * metricHoleRadius(size, fit), 0.1, 300.0);
   return metricIntersect(length(q) - hole, max(p.z - above, -depth - p.z));
}
