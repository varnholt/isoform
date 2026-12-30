// @node hoop
// @name Hoop
// @category Props
// @tags barrel ring, band, iron, metal, rivets, bucket, cask, chest band
// @order 3020
// @dress basic color=0.17,0.165,0.16 roughness=0.42 metallic=0.85
// @param radius float length 30 min=1 max=5000 label="Barrel: radius at the ends"
// @param belly float length 36 min=1 max=5000 label="Barrel: radius in the middle"
// @param height float length 90 min=1 max=5000 label="Barrel: length"
// @param place float scalar 0.2 min=0 max=1 step=0.01 label="Place on the barrel"
// @param width float length 6 min=0.2 max=1000 label="Width"
// @param thickness float length 0.8 min=0.05 max=100 label="Thickness"
// @param rivets float count 2 min=0 max=100 label="Rivets"
// @param spread float count 0 choices="At the joint|All round" label="Rivets sit"
// @param arc float angle 360 min=20 max=360 label="Arc"
float sdf(vec3 p)
{
   // lies on Staves with the same radii, length and arc in the same place; its joint is at the front (-y)
   float low = clamp(place * height - 0.5 * width, 0.0, max(height - width, 0.0));
   float high = min(low + width, height);
   float tall = high - low;
   float middle = 0.5 * (low + high);
   float t = min(thickness, 0.5 * min(radius, belly));
   float bevel = 0.25 * min(t, tall);
   float slope = machineBellySlope(radius, belly, height);
   float steep = sqrt(1.0 + slope * slope);
   float r = length(p.xy);
   float angle = atan(p.x, -p.y);
   float outer = r - machineBelly(clamp(p.z, low, high), radius, belly, height) - t;
   float level = abs(p.z - middle) - 0.5 * tall;
   float d = max(metricIntersect(max(outer, -1.25 * t - outer) / steep, level), (outer + level + bevel) / (1.0 + steep));
   if (arc < 6.28) d = max(d, machineSectorEnd(r, abs(angle) - 0.5 * arc));
   float count = floor(rivets + 0.5);
   if (count > 0.5)
   {
      float head = min(0.16 * tall, 1.6 * t);
      float seat = machineBelly(middle, radius, belly, height) + t;
      float sector = arc / count;
      if (spread < 0.5) sector = min(sector, 3.4 * head / seat);
      float a = machineRow(angle, count, sector);
      // the belly's slope in the middle of the hoop
      float lean = -4.0 * (belly - radius) * (2.0 * middle / height - 1.0) / height;
      vec2 n = normalize(vec2(1.0, -lean));
      vec2 q = vec2(r * cos(a) - seat, p.z - middle);
      d = min(d, machineRivet(vec3(q.y * n.x - q.x * n.y, r * sin(a), dot(q, n)), head, min(0.5 * t, head)));
   }
   return d;
}
