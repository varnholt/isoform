// @node countersunk_screw
// @name Countersunk Screw
// @category Fasteners
// @tags flat head, flush, allen, hex socket, machine screw, ISO 10642, DIN 7991
// @order 2030
// @param size float count 5 choices=M2|M2.5|M3|M4|M5|M6|M8|M10|M12 label="Size"
// @param shaft_length float length 20 min=2 max=300 label="Length"
// @param threaded bool scalar 1 label="Real thread"
// @param thread_length float length 0 min=0 max=300 zero="whole length" label="Thread length"
// @param clearance float length 0 min=0 max=0.5 step=0.05 label="Print clearance"
// @param head_width float length 0 min=0 max=300 zero=standard label="Head width"
float sdf(vec3 p)
{
   // the top of the head lies in z = 0, flush with the surface the screw is placed on; the length includes the head
   float m = metricDiameter(size);
   float wide = metricOwn(head_width, 2.0 * m, max(1.6 * m, 1.4 * metricCountersunkKey(size) + 0.2 * m), 300.0);
   float height = metricCountersunkHeight(size) + 0.5 * wide - m;
   float r = length(p.xy);
   float head = max(metricIntersect(r - 0.5 * wide, p.z), 0.7071068 * (r - 0.5 * m - height - p.z));
   head = max(head, -height - p.z);
   head = max(head, -metricSocket(p, metricCountersunkKey(size), 0.0, min(metricCountersunkDepth(size), 0.85 * height)));
   float tip = -max(shaft_length, height + 0.5 * m);
   return min(head, metricShaft(p, size, -height, tip, thread_length, threaded != 0, clearance));
}
