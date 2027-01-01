// @node cap_nut
// @name Cap Nut
// @category Fasteners
// @tags acorn, dome nut, crown, blind, hexagon, DIN 1587
// @order 2130
// @param size float count 5 choices=M2|M2.5|M3|M4|M5|M6|M8|M10|M12 label="Size"
// @param threaded bool scalar 1 label="Real thread"
// @param clearance float length 0 min=0 max=0.5 step=0.05 label="Print clearance"
// @param nut_width float length 0 min=0 max=300 zero=standard label="Width"
// @param nut_height float length 0 min=0 max=300 zero=standard label="Height"
float sdf(vec3 p)
{
   // stands on z = 0: a hexagon under a dome, with a bore that ends inside
   float flats = metricOwn(nut_width, metricAcrossFlats(size), metricLeastNut(size, clearance), 300.0);
   float radius = 0.5 * metricCapDiameter(size) * flats / metricAcrossFlats(size);
   // the hexagon and the bore grow with the height, the dome with the width
   float tall = metricCapHeight(size);
   float height = metricOwn(nut_height, tall, tall * max(1.05 * radius / (tall - metricNutHeight(size)), 3.85 * metricPitch(size) / metricCapDepth(size)), 300.0);
   float hexagon = metricNutHeight(size) * height / tall;
   float r = length(p.xy);
   float body = metricIntersect(metricHexagon(p.xy, flats), abs(p.z - 0.5 * hexagon) - 0.5 * hexagon);
   body = max(body, 0.5 * (r - 0.475 * flats) - 0.8660254 * p.z);
   body = max(body, 0.5 * (r - radius) + 0.8660254 * (p.z - hexagon));
   float middle = height - radius;
   float dome = length(vec3(p.xy, max(p.z - middle, 0.0))) - radius;
   body = min(body, max(dome, 0.5 * hexagon - p.z));
   float pitch = metricPitch(size);
   float major = 0.5 * metricDiameter(size) + clearance;
   float minor = major - metricMinorOffset(pitch);
   float depth = metricCapDepth(size) * height / tall;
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
