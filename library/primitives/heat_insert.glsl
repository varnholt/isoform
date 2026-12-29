// @node heat_insert
// @name Threaded Insert
// @category Fasteners
// @tags heat-set, heat set, melt, press-in, brass, plastic, 3D print, knurled, bushing
// @order 2160
// @param size float count 5 choices=M2|M2.5|M3|M4|M5|M6|M8|M10|M12 label="Size"
// @param threaded bool scalar 1 label="Real thread"
// @param clearance float length 0 min=0 max=0.5 step=0.05 label="Print clearance"
float sdf(vec3 p)
{
   // the opening lies in z = 0 and the insert points down, into the hole it is pressed or melted into
   float radius = 0.5 * metricInsertDiameter(size);
   float len = metricInsertLength(size);
   float core = 0.88 * radius;
   float band = 0.34 * len;
   float twist = 0.45 / radius;
   vec3 q = p + vec3(0.0, 0.0, len);
   float r = length(q.xy);
   float body = metricIntersect(r - core, abs(q.z - 0.5 * len) - 0.5 * len);
   body = max(body, 0.7071068 * (r - 0.84 * radius - q.z));
   // two bands of slanted ridges, one leaning left and one right, so the insert neither turns nor slips out
   float lower = abs(q.z - 0.16 * len - 0.5 * band) - 0.5 * band;
   float upper = abs(q.z - 0.6 * len - 0.5 * band) - 0.5 * band;
   float ridges = max(metricKnurl(q - vec3(0.0, 0.0, 0.16 * len), radius, 0.06 * radius, 24.0, twist), 0.7071068 * (r - core + lower));
   body = min(body, ridges);
   ridges = max(metricKnurl(q - vec3(0.0, 0.0, 0.6 * len + band), radius, 0.06 * radius, 24.0, -twist), 0.7071068 * (r - core + upper));
   body = min(body, ridges);
   return max(body, -metricBore(q, size, len, threaded != 0, min(clearance, 0.04 * metricDiameter(size))));
}
