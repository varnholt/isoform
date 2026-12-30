// @node outline_seam
// @name Outline Seam
// @category Panels
// @tags cut, drawn, freeform, custom shape, groove, gap, panel line, door, cover, hard surface, sci-fi
// @cutter
// @icon outline
// @order 2905
// @param points points length -30 -20 0  14 -20 0  30 -4 0  30 20 4  -14 20 4  -30 6 4 label="Points"
// @param groove float length 0.8 min=0.02 max=500 label="Groove width"
// @param depth float length 1.2 min=0.02 max=1000 label="Depth"
// @param bevel float length 0.3 min=0 max=100 label="Bevel"
// @param above float length 1 min=0 max=1000 label="Above surface"
float sdf(vec3 p)
{
   // Panel Seam along an outline drawn point by point; its middle follows the outline
   if (pointListCount(points) < 3) return 1e9;
   float side = abs(pointListDistance(points, p.xy)) - 0.5 * groove;
   return machinePocket(side, p.z, depth, min(bevel, depth), above);
}
