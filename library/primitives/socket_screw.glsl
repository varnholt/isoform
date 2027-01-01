// @node socket_screw
// @name Socket Head Screw
// @category Fasteners
// @tags allen, inbus, hex socket, cap screw, machine screw, ISO 4762, DIN 912
// @order 2010
// @param size float count 5 choices=M2|M2.5|M3|M4|M5|M6|M8|M10|M12 label="Size"
// @param shaft_length float length 20 min=2 max=300 label="Length"
// @param threaded bool scalar 1 label="Real thread"
// @param thread_length float length 0 min=0 max=300 zero="whole length" label="Thread length"
// @param clearance float length 0 min=0 max=0.5 step=0.05 label="Print clearance"
// @param head_width float length 0 min=0 max=300 zero=standard label="Head width"
// @param head_height float length 0 min=0 max=300 zero=standard label="Head height"
float sdf(vec3 p)
{
   // the head sits on z = 0 and the shaft points down, so the screw seats on the surface it is placed on
   float m = metricDiameter(size);
   float edge = 0.08 * m;
   float key = metricSocketKey(size);
   float wide = metricOwn(head_width, metricSocketHead(size), max(1.4 * key + 0.2 * m, 1.1 * m), 300.0);
   float high = metricOwn(head_height, m, 0.3 * m, 300.0);
   float r = length(p.xy);
   vec2 w = vec2(r - 0.5 * wide, abs(p.z - 0.5 * high) - 0.5 * high) + edge;
   float head = min(max(w.x, w.y), 0.0) + length(max(w, 0.0)) - edge;
   head = max(head, -metricSocket(p, key, high, metricSocketDepth(size) * high / m));
   // the shaft reaches a little into the head, below the socket
   return min(head, metricShaft(p, size, 0.0, -shaft_length, thread_length, threaded != 0, clearance));
}
