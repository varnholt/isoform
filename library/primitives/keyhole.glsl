// @node keyhole
// @name Keyhole
// @category Holes
// @tags wall mount, hanger, hang, hook, screw head
// @cutter
// @order 2270
// @param size float count 5 choices=M2|M2.5|M3|M4|M5|M6|M8|M10|M12 label="Size"
// @param fit float count 1 choices=Fine|Medium|Coarse label="Fit"
// @param travel float length 10 min=1 max=300 label="Slot length"
// @param gap float length 0.5 min=0 max=3 step=0.1 label="Head gap"
// @param depth float length 12 min=0.5 max=300 label="Depth"
// @param above float length 1 min=0 max=100 label="Above surface"
float sdf(vec3 p)
{
   // the screw head enters below and the screw ends up in z's axis, at the upper end (+y) of the slot
   float ends = max(p.z - above, -depth - p.z);
   float slot = length(vec2(p.x, p.y - clamp(p.y, -travel, 0.0))) - metricHoleRadius(size, fit);
   float entry = length(p.xy + vec2(0.0, travel)) - 0.5 * metricSocketHead(size) - gap;
   return metricIntersect(min(slot, entry), ends);
}
