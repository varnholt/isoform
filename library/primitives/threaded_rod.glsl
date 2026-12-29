// @node threaded_rod
// @name Threaded Rod
// @category Fasteners
// @tags stud, all thread, bar, spindle, DIN 976, DIN 975
// @order 2060
// @param size float count 5 choices=M2|M2.5|M3|M4|M5|M6|M8|M10|M12 label="Size"
// @param shaft_length float length 50 min=2 max=300 label="Length"
// @param threaded bool scalar 1 label="Real thread (off: plain shaft)"
// @param clearance float length 0 min=0 max=0.5 step=0.05 label="Print clearance"
float sdf(vec3 p)
{
   // stands on z = 0, with the same chamfer at both ends
   float m = metricDiameter(size);
   float pitch = metricPitch(size);
   float top = max(shaft_length, m);
   bool cut = (threaded != 0) && (metricShaftTurns(top, pitch) >= 2.0);
   float major = 0.5 * m - clearance;
   float radius = cut ? major - metricMinorOffset(pitch) : major;
   float chamfer = cut ? 0.5 * pitch : min(0.6 * pitch, 0.5 * top);
   float shaft = metricHeadless(p, size, top, 0.0, threaded != 0, clearance);
   return max(shaft, 0.7071068 * (length(p.xy) - radius + chamfer + p.z - top));
}
