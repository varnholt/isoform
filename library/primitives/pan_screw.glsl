// @node pan_screw
// @name Pan Head Screw
// @category Fasteners
// @tags torx, hexalobular, six lobe, star drive, machine screw, ISO 14583
// @order 2035
// @param size float count 5 choices=M2|M2.5|M3|M4|M5|M6|M8|M10|M12 label="Size"
// @param shaft_length float length 20 min=2 max=300 label="Length"
// @param threaded bool scalar 1 label="Real thread"
// @param thread_length float length 0 min=0 max=300 zero="whole length" label="Thread length"
// @param clearance float length 0 min=0 max=0.5 step=0.05 label="Print clearance"
// @param head_width float length 0 min=0 max=300 zero=standard label="Head width"
// @param head_height float length 0 min=0 max=300 zero=standard label="Head height"
// radius of the six-lobed outline; the lobes fade towards the axis, which keeps the gradient bounded there
float lobeRadius(vec2 q, float key)
{
   float fade = min(length(q) / (0.36 * key), 1.0);
   return key * (0.43 + 0.07 * fade * cos(6.0 * atan(q.y, q.x)));
}

float sdf(vec3 p)
{
   // the head sits on z = 0 and the shaft points down, so the screw seats on the surface it is placed on
   float key = metricLobeKey(size);
   float radius = 0.5 * metricOwn(head_width, metricPanHead(size), max(1.4 * key, 1.25 * metricDiameter(size)), 300.0);
   float height = metricOwn(head_height, metricPanHeight(size), 0.2 * metricDiameter(size), 2.0 * (radius - 0.56 * key));
   float round_edge = 0.5 * height;
   float r = length(p.xy);
   float head = metricIntersect(r - radius + round_edge, p.z - height + round_edge) - round_edge;
   head = max(head, -p.z);
   // six-lobed socket with a 45 degree entry chamfer
   float side = r - lobeRadius(p.xy, key);
   float entry = 0.04 * key;
   float socket = max(side / 1.6, height - metricLobeDepth(size) * height / metricPanHeight(size) - p.z);
   socket = min(socket, max((side - (p.z - height + entry)) / 1.9, height - entry - p.z));
   head = max(head, -socket);
   return min(head, metricShaft(p, size, 0.0, -shaft_length, thread_length, threaded != 0, clearance));
}
