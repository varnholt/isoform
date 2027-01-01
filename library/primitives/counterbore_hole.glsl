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
// @param hole_width float length 0 min=0 max=300 zero=standard label="Hole width"
// @param head_width float length 0 min=0 max=300 zero=standard label="Pocket width"
// @param head_height float length 0 min=0 max=300 zero=standard label="Pocket depth"
float sdf(vec3 p)
{
   // the head of a socket head screw disappears in the pocket: the screw belongs at the pocket's floor
   float m = metricDiameter(size);
   float hole = 0.5 * metricOwn(hole_width, 2.0 * metricHoleRadius(size, fit), 0.1, 300.0);
   float wide = 0.5 * metricOwn(head_width, metricCounterbore(size), 2.0 * hole, 300.0);
   float pocket = metricOwn(head_height, m + (m > 6.5 ? 0.6 : 0.4), 0.05, 300.0) + recess;
   float r = length(p.xy);
   float head = metricIntersect(r - wide, max(p.z - above, -pocket - p.z));
   return min(head, metricIntersect(r - hole, max(p.z - above, -max(depth, pocket) - p.z)));
}
