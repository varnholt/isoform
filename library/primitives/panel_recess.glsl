// @node panel_recess
// @name Panel Recess
// @category Panels
// @tags cut, sunken panel, pocket, slot, notch, step, inset, port, screen, button, hard surface, sci-fi
// @cutter
// @order 2901
// @param width float length 60 min=0.5 max=5000 label="Width"
// @param panel_length float length 40 min=0.5 max=5000 label="Length"
// @param depth float length 3 min=0.05 max=1000 label="Depth"
// @param corner float length 6 min=0 max=2500 label="Corner"
// @param style float count 0 choices=Rounded|Angled label="Corner shape"
// @param bevel float length 0.6 min=0 max=100 label="Bevel"
// @param step_depth float length 0 min=0 max=1000 label="Second step"
// @param step_inset float length 5 min=0 max=1000 label="Step width"
// @param above float length 1 min=0 max=1000 label="Above surface"
float sdf(vec3 p)
{
   // cuts down from z = 0; at an edge it makes a notch, with corners of half the length a slot
   vec2 half_size = 0.5 * vec2(width, panel_length);
   vec2 q = vec2(p.x, p.y);
   float side = machinePanel(q, half_size, corner, style);
   float d = machinePocket(side, p.z, depth, min(bevel, depth), above);
   if (step_depth > 0.0)
   {
      float inset = min(step_inset, 0.45 * min(width, panel_length));
      side = machinePanel(q, half_size - inset, max(corner - (style > 0.5 ? 0.5857864 : 1.0) * inset, 0.0), style);
      d = min(d, machinePocket(side, p.z + depth, step_depth, min(bevel, min(step_depth, 0.5 * inset)), 0.5 * depth));
   }
   return d;
}
