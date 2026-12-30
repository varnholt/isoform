// @node raised_outline
// @name Raised Outline
// @category Panels
// @tags drawn, freeform, custom shape, plate, cover, armour, armor, greeble, boss, pad, hard surface, sci-fi
// @icon outline
// @order 2906
// @param points points length -30 -20 0  14 -20 0  30 -4 0  30 20 4  -14 20 4  -30 6 4 label="Points"
// @param height float length 2 min=0.05 max=1000 label="Height"
// @param bevel float length 0.6 min=0 max=100 label="Bevel"
float sdf(vec3 p)
{
   // Raised Panel with an outline drawn point by point; lies on z = 0
   if (pointListCount(points) < 3) return 1e9;
   float side = pointListDistance(points, p.xy);
   float d = metricIntersect(side, abs(p.z - 0.5 * height) - 0.5 * height);
   return max(d, 0.7071068 * (side + p.z - height + min(bevel, 0.9 * height)));
}
