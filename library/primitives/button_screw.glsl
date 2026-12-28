// @node button_screw
// @name Button Head Screw
// @category Fasteners
// @tags allen, inbus, hex socket, round head, dome, machine screw, ISO 7380
// @order 2040
// @param size float count 5 choices=M2|M2.5|M3|M4|M5|M6|M8|M10|M12 label="Size"
// @param shaft_length float length 20 min=2 max=300 label="Length"
// @param threaded bool scalar 1 label="Real thread (off: plain shaft)"
// @param thread_length float length 0 min=0 max=300 label="Thread length (0: all of it)"
// @param clearance float length 0 min=0 max=0.5 step=0.05 label="Print clearance"
float sdf(vec3 p)
{
   // the head sits on z = 0 and the shaft points down, so the screw seats on the surface it is placed on
   float radius = 0.5 * metricButtonHead(size);
   float height = metricButtonHeight(size);
   float key = metricButtonKey(size);
   float edge = 0.1 * height;
   float flat_top = 0.72 * key;
   // the dome is the part of a ball that runs from the edge of the head to its flat top
   float middle = 0.5 * (flat_top * flat_top + height * height - radius * radius - edge * edge) / (height - edge);
   float ball = length(vec2(radius, edge - middle));
   float r = length(p.xy);
   float head = metricIntersect(r - radius, abs(p.z - 0.5 * height) - 0.5 * height);
   head = max(head, length(p - vec3(0.0, 0.0, middle)) - ball);
   head = max(head, -metricSocket(p, key, height, metricButtonDepth(size)));
   return min(head, metricShaft(p, size, 0.0, -shaft_length, thread_length, threaded != 0, clearance));
}
