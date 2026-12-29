// @node washer
// @name Washer
// @category Fasteners
// @tags flat, ring, shim, disc, ISO 7089, DIN 125
// @order 2140
// @param size float count 5 choices=M2|M2.5|M3|M4|M5|M6|M8|M10|M12 label="Size"
float sdf(vec3 p)
{
   // lies on z = 0
   float height = metricWasherHeight(size);
   float inner = 0.5 * metricWasherHole(size);
   float outer = 0.5 * metricWasherDiameter(size);
   float side = abs(length(p.xy) - 0.5 * (inner + outer)) - 0.5 * (outer - inner);
   float level = abs(p.z - 0.5 * height) - 0.5 * height;
   return max(metricIntersect(side, level), 0.7071068 * (side + level + 0.15 * height));
}
