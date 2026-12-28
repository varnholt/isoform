// @node cap_nut
// @name Cap Nut
// @category Fasteners
// @tags acorn, dome nut, crown, blind, hexagon, DIN 1587
// @order 2130
// @param size float count 5 choices=M2|M2.5|M3|M4|M5|M6|M8|M10|M12 label="Size"
// @param threaded bool scalar 1 label="Real thread (off: plain bore)"
// @param clearance float length 0 min=0 max=0.5 step=0.05 label="Print clearance"
float sdf(vec3 p)
{
   // stands on z = 0: a hexagon under a dome, with a bore that ends inside
   float flats = metricAcrossFlats(size);
   float hexagon = metricNutHeight(size);
   float radius = 0.5 * metricCapDiameter(size);
   float r = length(p.xy);
   float body = metricIntersect(metricHexagon(p.xy, flats), abs(p.z - 0.5 * hexagon) - 0.5 * hexagon);
   body = max(body, 0.5 * (r - 0.475 * flats) - 0.8660254 * p.z);
   body = max(body, 0.5 * (r - radius) + 0.8660254 * (p.z - hexagon));
   float middle = metricCapHeight(size) - radius;
   float dome = length(vec3(p.xy, max(p.z - middle, 0.0))) - radius;
   body = min(body, max(dome, 0.5 * hexagon - p.z));
   float pitch = metricPitch(size);
   float major = 0.5 * metricDiameter(size) + clearance;
   float minor = major - metricMinorOffset(pitch);
   float depth = metricCapDepth(size);
   float cut = depth - metricMinorOffset(pitch);
   float margin = metricBoreMargin(cut, pitch);
   float bore = r - major;
   if (threaded != 0)
   {
      bore = metricThread(p - vec3(0.0, 0.0, margin), major, minor, pitch, floor(cut / pitch - 1.2));
   }
   bore = max(max(bore, p.z - depth), 0.7071068 * (r - minor + p.z - depth));
   bore = min(bore, 0.7071068 * (r - major - margin + p.z));
   return max(body, -bore);
}
