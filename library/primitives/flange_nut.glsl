// @node flange_nut
// @name Flange Nut
// @category Fasteners
// @tags hexagon, collar, washer nut, DIN 6923, ISO 4161
// @replaced_by metric_nut
// @order 2120
// @param size float count 5 choices=M2|M2.5|M3|M4|M5|M6|M8|M10|M12 label="Size"
// @param threaded bool scalar 1 label="Real thread"
// @param clearance float length 0 min=0 max=0.5 step=0.05 label="Print clearance"
float sdf(vec3 p)
{
   // the flange lies on z = 0
   float flats = metricFlangeFlats(size);
   float height = metricFlangeHeight(size);
   float radius = 0.5 * metricFlangeDiameter(size);
   float r = length(p.xy);
   float level = abs(p.z - 0.5 * height) - 0.5 * height;
   float body = metricIntersect(metricHexagon(p.xy, flats), level);
   body = max(body, 0.5 * (r - 0.475 * flats) + 0.8660254 * (p.z - height));
   // its upper side rises 0.4 mm per mm towards the hexagon
   float flange = max(metricIntersect(r - radius, -p.z), 0.9284767 * (p.z - metricFlangeEdge(size) - 0.4 * (radius - r)));
   body = min(body, max(flange, p.z - 0.5 * height));
   return max(body, -metricBore(p, size, height, threaded != 0, clearance));
}
