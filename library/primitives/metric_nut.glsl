// @node metric_nut
// @name Hex Nut
// @category Fasteners
// @tags hexagon, bolt, ISO 4032, DIN 934
// @order 2100
// @param size float count 5 choices=M2|M2.5|M3|M4|M5|M6|M8|M10|M12 label="Size"
// @param threaded bool scalar 1 label="Real thread (off: plain bore)"
// @param clearance float length 0 min=0 max=0.5 step=0.05 label="Print clearance"
float sdf(vec3 p)
{
   // stands on z = 0
   float flats = metricAcrossFlats(size);
   float height = metricNutHeight(size);
   float pitch = metricPitch(size);
   float r = length(p.xy);
   float level = abs(p.z - 0.5 * height) - 0.5 * height;
   float body = metricIntersect(metricHexagon(p.xy, flats), level);
   body = max(body, 0.5 * (r - 0.475 * flats) + 0.8660254 * level);
   float major = 0.5 * metricDiameter(size) + clearance;
   float turns = floor(height / pitch - 1.2);
   float margin = 0.5 * (height - (turns + 1.0) * pitch);
   float bore = r - major;
   if (threaded != 0)
   {
      bore = metricThread(p - vec3(0.0, 0.0, margin), major, major - metricMinorOffset(pitch), pitch, turns);
   }
   bore = min(bore, 0.7071068 * (r - major - margin - level));
   return max(body, -bore);
}
