// @node insert_hole
// @name Insert Hole
// @category Holes
// @tags heat-set, heat set, threaded insert, melt, press fit, boss, 3D print, plastic
// @cutter
// @order 2245
// @param size float count 2 choices=M2|M2.5|M3|M4|M5|M6|M8|M10|M12 label="Insert"
// @param wider float length 0 min=-0.5 max=0.5 step=0.05 label="Wider"
// @param extra float length 1.5 min=0 max=100 label="Extra depth"
// @param above float length 5 min=0 max=100 label="Above surface"
float sdf(vec3 p)
{
   // starts at the surface in z = 0 and points down, like the Threaded Insert that goes into it. About a tenth narrower
   // than the insert, whose ridges melt into the wall; the extra depth takes the molten plastic and the screw's tip
   float radius = 0.445 * metricInsertDiameter(size) + 0.5 * wider;
   return metricIntersect(length(p.xy) - radius, max(p.z - above, -metricInsertLength(size) - extra - p.z));
}
