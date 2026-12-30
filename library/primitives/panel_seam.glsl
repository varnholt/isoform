// @node panel_seam
// @name Panel Seam
// @category Panels
// @tags cut, groove, gap, panel line, door, cover, outline, hard surface, sci-fi
// @cutter
// @order 2903
// @param width float length 60 min=0.5 max=5000 label="Width"
// @param panel_length float length 40 min=0.5 max=5000 label="Length"
// @param corner float length 6 min=0 max=2500 label="Corner"
// @param style float count 0 choices=Rounded|Angled label="Corner shape"
// @param groove float length 0.8 min=0.02 max=500 label="Groove width"
// @param depth float length 1.2 min=0.02 max=1000 label="Depth"
// @param bevel float length 0.3 min=0 max=100 label="Bevel"
// @param above float length 1 min=0 max=1000 label="Above surface"
float sdf(vec3 p)
{
   // a groove cut down from z = 0; its middle follows the outline
   float side = abs(machinePanel(vec2(p.x, p.y), 0.5 * vec2(width, panel_length), corner, style)) - 0.5 * groove;
   return machinePocket(side, p.z, depth, min(bevel, depth), above);
}
