// @node tapped_hole
// @name Tapped Hole
// @category Holes
// @tags threaded hole, internal thread, core hole, tap, drill
// @cutter
// @order 2240
// @param size float count 5 choices=M2|M2.5|M3|M4|M5|M6|M8|M10|M12 label="Size"
// @param depth float length 12 min=0.5 max=300 label="Depth"
// @param threaded bool scalar 1 label="Real thread"
// @param clearance float length 0 min=0 max=0.5 step=0.05 label="Print clearance"
// @param above float length 5 min=0 max=100 label="Above surface"
float sdf(vec3 p)
{
   float pitch = metricPitch(size);
   float major = 0.5 * metricDiameter(size) + clearance;
   float minor = major - metricMinorOffset(pitch);
   float turns = floor(depth / pitch - 1.5);
   float r = length(p.xy);
   float ends = max(p.z - above, -depth - p.z);
   float bore = metricIntersect(r - minor, ends);
   if ((threaded != 0) && (turns >= 2.0))
   {
      // the thread runs out at the top, below the chamfer
      float start = -(turns + 1.5) * pitch;
      bore = max(metricThread(p - vec3(0.0, 0.0, start), major, minor, pitch, turns), ends);
   }
   // chamfer: half a pitch wider than the thread at the surface
   float mouth = major + 0.5 * pitch;
   return min(bore, max(metricIntersect(r - mouth, ends), 0.7071068 * (r - mouth - p.z)));
}
