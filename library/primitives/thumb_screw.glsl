// @node thumb_screw
// @name Thumb Screw
// @category Fasteners
// @tags knurled, finger, hand screw, knob, tool-less, DIN 464, DIN 653
// @order 2045
// @param size float count 5 choices=M2|M2.5|M3|M4|M5|M6|M8|M10|M12 label="Size"
// @param shaft_length float length 20 min=2 max=300 label="Length"
// @param threaded bool scalar 1 label="Real thread"
// @param thread_length float length 0 min=0 max=300 zero="whole length" label="Thread length"
// @param clearance float length 0 min=0 max=0.5 step=0.05 label="Print clearance"
// @param head_width float length 0 min=0 max=300 zero=standard label="Head width"
// @param head_height float length 0 min=0 max=300 zero=standard label="Head height"
float sdf(vec3 p)
{
   // the shoulder sits on z = 0 and the shaft points down; the knurled grip is on top of the shoulder
   float radius = 0.5 * metricOwn(head_width, metricThumbHead(size), 1.2 * metricThumbShoulder(size), 300.0);
   float height = metricOwn(head_height, metricThumbHeight(size), 0.25 * radius * metricThumbHeight(size) / metricThumbGrip(size), 300.0);
   float grip = metricThumbGrip(size) * height / metricThumbHeight(size);
   float r = length(p.xy);
   float level = abs(p.z - height + 0.5 * grip) - 0.5 * grip;
   float head = max(metricKnurl(p, radius, 0.045 * radius, 30.0, 0.0), level);
   head = max(head, 0.7071068 * (r - 0.92 * radius + level));
   float shoulder = metricIntersect(r - 0.5 * metricThumbShoulder(size), max(-p.z, p.z - height + 0.5 * grip));
   return min(min(head, shoulder), metricShaft(p, size, 0.0, -shaft_length, thread_length, threaded != 0, clearance));
}
