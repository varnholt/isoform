// @node dome_rivet
// @name Dome Rivet
// @category Fasteners
// @tags round head, button, snap head, steel, aircraft, sheet metal, DIN 660
// @order 2180
// @param size float count 3 choices=2mm|2.5mm|3mm|4mm|5mm|6mm|8mm|10mm|12mm label="Diameter"
// @param shaft_length float length 10 min=2 max=300 label="Length"
// @param head_width float length 0 min=0 max=300 zero=standard label="Head width"
// @param head_height float length 0 min=0 max=300 zero=standard label="Head height"
float sdf(vec3 p)
{
   // the head sits on z = 0 and the shank points down
   float m = metricDiameter(size);
   float rim = 0.5 * metricOwn(head_width, 1.75 * m, 1.1 * m, 300.0);
   float high = metricOwn(head_height, 0.6 * m, 0.1 * m, rim);
   float ball = 0.5 * (rim * rim + high * high) / high;  // through the rim and the top
   float head = max(length(p - vec3(0.0, 0.0, high - ball)) - ball, -p.z);
   return min(head, metricShaft(p, size, 0.0, -shaft_length, 0.0, false, 0.0));
}
