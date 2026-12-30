// @node flat_rivet
// @name Flat Rivet
// @category Fasteners
// @tags countersunk, flush, steel, aircraft, sheet metal, DIN 661
// @replaced_by dome_rivet
// @order 2190
// @param size float count 3 choices=2mm|2.5mm|3mm|4mm|5mm|6mm|8mm|10mm|12mm label="Diameter"
// @param shaft_length float length 10 min=2 max=300 label="Length"
float sdf(vec3 p)
{
   // the top of the head lies in z = 0, flush with the sheet it is sunk into; the head is a 75 degree cone
   float m = metricDiameter(size);
   float land = 0.05 * m;
   float r = length(p.xy);
   float height = land + 0.4886971 * m;
   float head = max(metricIntersect(r - 0.875 * m, p.z), 0.7933533 * (r - 0.875 * m) - 0.6087614 * (p.z + land));
   head = max(head, -height - p.z);
   return min(head, metricShaft(p, size, -height, -max(shaft_length, height + 0.5 * m), 0.0, false, 0.0));
}
