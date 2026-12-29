// @node dome_rivet
// @name Dome Rivet
// @category Fasteners
// @tags round head, button, snap head, steel, aircraft, sheet metal, DIN 660
// @order 2180
// @param size float count 3 choices=2mm|2.5mm|3mm|4mm|5mm|6mm|8mm|10mm|12mm label="Diameter"
// @param shaft_length float length 10 min=2 max=300 label="Length"
float sdf(vec3 p)
{
   // the head sits on z = 0 and the shank points down
   float m = metricDiameter(size);
   float ball = 0.9380208 * m;  // through the rim, 1.75 diameters wide, and the top, 0.6 diameters high
   float head = max(length(p - vec3(0.0, 0.0, 0.6 * m - ball)) - ball, -p.z);
   return min(head, metricShaft(p, size, 0.0, -shaft_length, 0.0, false, 0.0));
}
