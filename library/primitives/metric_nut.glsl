// @node metric_nut
// @name Hex Nut
// @category Fasteners
// @tags hexagon, bolt, ISO 4032, DIN 934
// @order 2100
// @param size float count 5 choices=M2|M2.5|M3|M4|M5|M6|M8|M10|M12 label="Size"
// @param threaded bool scalar 1 label="Real thread"
// @param clearance float length 0 min=0 max=0.5 step=0.05 label="Print clearance"
// @param nut_width float length 0 min=0 max=300 zero=standard label="Width"
// @param nut_height float length 0 min=0 max=300 zero=standard label="Height"
float sdf(vec3 p)
{
   // stands on z = 0
   float height = metricOwn(nut_height, metricNutHeight(size), 3.3 * metricPitch(size), 300.0);
   float flats = metricOwn(nut_width, metricAcrossFlats(size), metricLeastNut(size, clearance), 8.0 * height);
   float r = length(p.xy);
   float level = abs(p.z - 0.5 * height) - 0.5 * height;
   float body = metricIntersect(metricHexagon(p.xy, flats), level);
   body = max(body, 0.5 * (r - 0.475 * flats) + 0.8660254 * level);
   return max(body, -metricBore(p, size, height, threaded != 0, clearance));
}
