// @node standoff
// @name Standoff
// @category Fasteners
// @tags spacer, hexagon, distance bolt, PCB, pillar, male female
// @order 2170
// @param size float count 5 choices=M2|M2.5|M3|M4|M5|M6|M8|M10|M12 label="Size"
// @param shaft_length float length 20 min=2 max=300 label="Length"
// @param stud_length float length 8 min=0 max=300 zero=none label="Stud"
// @param threaded bool scalar 1 label="Real thread"
// @param clearance float length 0 min=0 max=0.5 step=0.05 label="Print clearance"
// @param nut_width float length 0 min=0 max=300 zero=standard label="Width"
float sdf(vec3 p)
{
   // stands on z = 0 with the stud below; without a stud the thread goes all the way through
   float m = metricDiameter(size);
   float pitch = metricPitch(size);
   float height = max(shaft_length, 1.2 * m);
   float flats = metricOwn(nut_width, metricAcrossFlats(size), metricLeastNut(size, clearance), 8.0 * height);
   float r = length(p.xy);
   float level = abs(p.z - 0.5 * height) - 0.5 * height;
   float body = metricIntersect(metricHexagon(p.xy, flats), level);
   body = max(body, 0.5 * (r - 0.475 * flats) + 0.8660254 * level);
   if (stud_length <= 0.0)
   {
      return max(body, -metricBore(p, size, height, threaded != 0, clearance));
   }
   float major = 0.5 * m + clearance;
   float minor = major - metricMinorOffset(pitch);
   float depth = min(height - 1.5 * pitch, 2.5 * m);
   float cut = depth - metricMinorOffset(pitch);
   float margin = metricBoreMargin(cut, pitch);
   float below = height - p.z;
   float bore = r - major;
   if (threaded != 0)
   {
      bore = metricThread(p - vec3(0.0, 0.0, height - cut + margin), major, minor, pitch, floor(cut / pitch - 1.2));
   }
   bore = max(max(bore, below - depth), 0.7071068 * (r - minor + below - depth));
   bore = min(bore, 0.7071068 * (r - major - margin + below));
   return min(max(body, -bore), metricShaft(p, size, 0.0, -stud_length, 0.0, threaded != 0, clearance));
}
