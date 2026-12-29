// @node nut_trap
// @name Nut Trap
// @category Holes
// @tags nut pocket, hexagon, captive nut, 3d print, insert
// @cutter
// @order 2250
// @param size float count 5 choices=M2|M2.5|M3|M4|M5|M6|M8|M10|M12 label="Size"
// @param fit float count 1 choices=Fine|Medium|Coarse label="Fit"
// @param depth float length 12 min=0.5 max=300 label="Depth"
// @param recess float length 0 min=0 max=100 label="Extra sink"
// @param gap float length 0.2 min=0 max=1 step=0.05 label="Nut gap"
// @param above float length 1 min=0 max=100 label="Above surface"
float sdf(vec3 p)
{
   // a hex nut lies in the pocket, flush with the surface, and the screw comes through from the other side
   float pocket = metricNutHeight(size) + recess;
   float nut = metricIntersect(metricHexagon(p.xy, metricAcrossFlats(size) + 2.0 * gap), max(p.z - above, -pocket - p.z));
   float hole = metricIntersect(length(p.xy) - metricHoleRadius(size, fit), max(p.z - above, -max(depth, pocket) - p.z));
   return min(nut, hole);
}
