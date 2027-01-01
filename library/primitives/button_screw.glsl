// @node button_screw
// @name Button Head Screw
// @category Fasteners
// @tags allen, inbus, hex socket, round head, dome, machine screw, ISO 7380
// @order 2040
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
   float key = metricButtonKey(size);
   float flat_top = 0.72 * key;
   float radius = 0.5 * metricOwn(head_width, metricButtonHead(size), max(1.7 * key, 1.2 * metricDiameter(size)), 300.0);
   // a higher dome would be wider than the head
   float highest = sqrt(radius * radius - flat_top * flat_top);
   float height = metricOwn(head_height, metricButtonHeight(size), 0.2 * metricDiameter(size), highest);
   float edge = 0.1 * height;
   // the dome is the part of a ball that runs from the edge of the head to its flat top
   float middle = 0.5 * (flat_top * flat_top + height * height - radius * radius - edge * edge) / (height - edge);
   float ball = length(vec2(radius, edge - middle));
   float r = length(p.xy);
   float head = metricIntersect(r - radius, abs(p.z - 0.5 * height) - 0.5 * height);
   head = max(head, length(p - vec3(0.0, 0.0, middle)) - ball);
   head = max(head, -metricSocket(p, key, height, metricButtonDepth(size) * height / metricButtonHeight(size)));
   return min(head, metricShaft(p, size, 0.0, -shaft_length, thread_length, threaded != 0, clearance));
}
