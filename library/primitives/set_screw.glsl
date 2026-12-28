// @node set_screw
// @name Set Screw
// @category Fasteners
// @tags grub screw, allen, inbus, hex socket, headless, flat point, ISO 4026, DIN 913
// @order 2050
// @param size float count 5 choices=M2|M2.5|M3|M4|M5|M6|M8|M10|M12 label="Size"
// @param shaft_length float length 20 min=2 max=300 label="Length"
// @param threaded bool scalar 1 label="Real thread (off: plain shaft)"
// @param clearance float length 0 min=0 max=0.5 step=0.05 label="Print clearance"
float sdf(vec3 p)
{
   // the end with the socket lies in z = 0 and the screw points down; the clearance leaves a wall around the socket
   float m = metricDiameter(size);
   float depth = metricSetDepth(size);
   float tip = -max(shaft_length, depth + 0.3 * m);
   float shaft = metricHeadless(p, size, 0.0, tip, threaded != 0, min(clearance, 0.04 * m));
   return max(shaft, -metricSocket(p, metricSetKey(size), 0.0, depth));
}
