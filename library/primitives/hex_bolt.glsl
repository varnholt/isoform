// @node hex_bolt
// @name Hex Bolt
// @category Fasteners
// @tags hexagon, machine screw, screw, ISO 4017, DIN 933
// @order 2020
// @param size float count 5 choices=M2|M2.5|M3|M4|M5|M6|M8|M10|M12 label="Size"
// @param shaft_length float length 20 min=2 max=300 label="Length"
// @param threaded bool scalar 1 label="Real thread (off: plain shaft)"
// @param thread_length float length 0 min=0 max=300 label="Thread length (0: all of it)"
// @param clearance float length 0 min=0 max=0.5 step=0.05 label="Print clearance"
float sdf(vec3 p)
{
   // the head sits on z = 0 and the shaft points down, so the bolt seats on the surface it is placed on
   float flats = metricAcrossFlats(size);
   float height = metricHexHeadHeight(size);
   float face = 0.05 * metricDiameter(size);
   float r = length(p.xy);
   float head = metricIntersect(metricHexagon(p.xy, flats), abs(p.z - 0.5 * (face + height)) - 0.5 * (height - face));
   head = max(head, 0.5 * (r - 0.475 * flats) + 0.8660254 * (p.z - height));
   head = min(head, metricIntersect(r - 0.475 * flats, abs(p.z - face) - face));
   return min(head, metricShaft(p, size, 0.0, -shaft_length, thread_length, threaded != 0, clearance));
}
