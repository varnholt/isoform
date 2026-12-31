// @node counterbore_hole
// @name Counterbore Hole
// @category Holes
// @tags socket head, sink, pocket, allen, cap screw, DIN 974
// @cutter
// @order 2220
// @param size float count 5 choices=M2|M2.5|M3|M4|M5|M6|M8|M10|M12 label="Size"
// @param fit float count 1 choices=Fine|Medium|Coarse label="Fit"
// @param depth float length 12 min=0.5 max=300 label="Depth"
// @param recess float length 0 min=0 max=100 label="Extra sink"
// @param above float length 5 min=0 max=100 label="Above surface"
float sdf(vec3 p)
{
   // the head of a socket head screw disappears in the pocket: the screw belongs at the pocket's floor
   float m = metricDiameter(size);
   float pocket = m + (m > 6.5 ? 0.6 : 0.4) + recess;
   float r = length(p.xy);
   float head = metricIntersect(r - 0.5 * metricCounterbore(size), max(p.z - above, -pocket - p.z));
   return min(head, metricIntersect(r - metricHoleRadius(size, fit), max(p.z - above, -max(depth, pocket) - p.z)));
}
