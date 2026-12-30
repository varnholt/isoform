// @node staves
// @name Staves
// @category Props
// @tags barrel, cask, keg, bucket, tub, planks, wood, round lid, chest lid, curved boards
// @order 3010
// @dress planks
// @param radius float length 30 min=1 max=5000 label="Radius at the ends"
// @param belly float length 36 min=1 max=5000 label="Radius in the middle"
// @param height float length 90 min=1 max=5000 label="Length"
// @param thickness float length 4 min=0.1 max=500 label="Thickness"
// @param staves float count 18 min=2 max=120 label="Staves"
// @param gap float length 0.3 min=0.02 max=500 label="Gap"
// @param edge float length 0.7 min=0.02 max=50 label="Bevel"
// @param arc float angle 360 min=20 max=360 label="Arc"
float sdf(vec3 p)
{
   // boards round the z axis that stand on z = 0; less than a full circle is centred on the front (-y)
   float count = floor(staves + 0.5);
   float least = min(radius, belly);
   float half_angle = 0.5 * arc / count;
   float t = min(thickness, 0.6 * least);
   float half_wide = (least - t) * sin(min(half_angle, 1.5707963));
   float space = min(0.5 * gap, 0.4 * half_wide);
   float bevel = min(edge, min(0.3 * min(t, height), 0.4 * (half_wide - space)));
   float slope = machineBellySlope(radius, belly, height);
   float steep = sqrt(1.0 + slope * slope);
   float r = length(p.xy);
   float outer = r - machineBelly(p.z, radius, belly, height);
   float angle = atan(p.x, -p.y);
   float off = machineRow(angle, count, 2.0 * half_angle);
   surface_part = floor((angle - off) / (2.0 * half_angle) + 0.5 * count) + 1.0;
   off = abs(off);
   float side = space + machineSectorEnd(r, off - half_angle);
   float level = abs(p.z - 0.5 * height) - 0.5 * height;
   float d = max(metricIntersect(max(outer, -t - outer) / steep, level), side);
   return max(d, (outer + max(side, level) + bevel) / (1.0 + steep));
}
