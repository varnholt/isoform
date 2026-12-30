// @node outline_recess
// @name Outline Recess
// @category Panels
// @tags cut, drawn, freeform, custom shape, sunken panel, pocket, notch, step, inset, hard surface, sci-fi
// @cutter
// @icon outline
// @order 2904
// @param points points length -30 -20 0  14 -20 0  30 -4 0  30 20 4  -14 20 4  -30 6 4 label="Points"
// @param depth float length 3 min=0.05 max=1000 label="Depth"
// @param bevel float length 0.6 min=0 max=100 label="Bevel"
// @param step_depth float length 0 min=0 max=1000 label="Second step"
// @param step_inset float length 5 min=0 max=1000 label="Step width"
// @param above float length 1 min=0 max=1000 label="Above surface"
float sdf(vec3 p)
{
   // Panel Recess with an outline drawn point by point, as in the Outline profile
   if (pointListCount(points) < 3) return 1e9;
   float side = pointListDistance(points, p.xy);
   float d = machinePocket(side, p.z, depth, min(bevel, depth), above);
   if (step_depth > 0.0)
   {
      d = min(d, machinePocket(side + step_inset, p.z + depth, step_depth, min(bevel, min(step_depth, 0.5 * step_inset)), 0.5 * depth));
   }
   return d;
}
