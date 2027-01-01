// @node washer
// @name Washer
// @category Fasteners
// @tags flat, ring, shim, disc, ISO 7089, DIN 125
// @order 2140
// @param size float count 5 choices=M2|M2.5|M3|M4|M5|M6|M8|M10|M12 label="Size"
// @param hole float length 0 min=0 max=300 zero=standard label="Hole"
// @param outside float length 0 min=0 max=300 zero=standard label="Outside"
// @param thickness float length 0 min=0 max=300 zero=standard label="Thickness"
float sdf(vec3 p)
{
   // lies on z = 0
   float height = metricOwn(thickness, metricWasherHeight(size), 0.05, 300.0);
   float inner = 0.5 * metricOwn(hole, metricWasherHole(size), 0.1, 300.0);
   float outer = 0.5 * metricOwn(outside, metricWasherDiameter(size), 2.0 * inner + 0.8 * height, 600.0);
   float side = abs(length(p.xy) - 0.5 * (inner + outer)) - 0.5 * (outer - inner);
   float level = abs(p.z - 0.5 * height) - 0.5 * height;
   return max(metricIntersect(side, level), 0.7071068 * (side + level + 0.15 * height));
}
