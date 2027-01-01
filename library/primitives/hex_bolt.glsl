// @node hex_bolt
// @name Hex Bolt
// @category Fasteners
// @tags hexagon, machine screw, screw, ISO 4017, DIN 933
// @order 2020
// @param size float count 5 choices=M2|M2.5|M3|M4|M5|M6|M8|M10|M12 label="Size"
// @param shaft_length float length 20 min=2 max=300 label="Length"
// @param threaded bool scalar 1 label="Real thread"
// @param thread_length float length 0 min=0 max=300 zero="whole length" label="Thread length"
// @param clearance float length 0 min=0 max=0.5 step=0.05 label="Print clearance"
// @param head_width float length 0 min=0 max=300 zero=standard label="Head width"
// @param head_height float length 0 min=0 max=300 zero=standard label="Head height"
float sdf(vec3 p)
{
   // the head sits on z = 0 and the shaft points down, so the bolt seats on the surface it is placed on
   float height = metricOwn(head_height, metricHexHeadHeight(size), 0.2 * metricDiameter(size), 300.0);
   float flats = metricOwn(head_width, metricAcrossFlats(size), 1.25 * metricDiameter(size), 12.0 * (height - 0.05 * metricDiameter(size)));
   float face = 0.05 * metricDiameter(size);
   float r = length(p.xy);
   float head = metricIntersect(metricHexagon(p.xy, flats), abs(p.z - 0.5 * (face + height)) - 0.5 * (height - face));
   head = max(head, 0.5 * (r - 0.475 * flats) + 0.8660254 * (p.z - height));
   head = min(head, metricIntersect(r - 0.475 * flats, abs(p.z - face) - face));
   return min(head, metricShaft(p, size, 0.0, -shaft_length, thread_length, threaded != 0, clearance));
}
