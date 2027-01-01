// @node lock_nut
// @name Lock Nut
// @category Fasteners
// @tags nyloc, nylock, nylon insert, self-locking, stop nut, DIN 985
// @order 2110
// @param size float count 5 choices=M2|M2.5|M3|M4|M5|M6|M8|M10|M12 label="Size"
// @param threaded bool scalar 1 label="Real thread"
// @param clearance float length 0 min=0 max=0.5 step=0.05 label="Print clearance"
// @param nut_width float length 0 min=0 max=300 zero=standard label="Width"
// @param nut_height float length 0 min=0 max=300 zero=standard label="Height"
float sdf(vec3 p)
{
   // stands on z = 0: a hexagon with a round collar that holds the plastic ring
   float least = max(metricLeastNut(size, clearance), 2.6 * (0.5 * metricDiameter(size) + clearance));
   float height = metricOwn(nut_height, metricLockHeight(size), 5.0 * metricPitch(size), 300.0);
   float flats = metricOwn(nut_width, metricLockFlats(size), least, 1.4 * height + 1.25 * metricDiameter(size));
   float hexagon = height * 2.0 / 3.0;
   float major = 0.5 * metricDiameter(size) + clearance;
   float r = length(p.xy);
   float level = abs(p.z - 0.5 * hexagon) - 0.5 * hexagon;
   float body = metricIntersect(metricHexagon(p.xy, flats), level);
   body = max(body, 0.5 * (r - 0.475 * flats) + 0.8660254 * level);
   float lip = 1.1 * major;
   float edge = 0.5 * (0.44 * flats - lip);
   vec2 w = vec2(r - 0.44 * flats, abs(p.z - 0.5 * height) - 0.5 * height) + edge;
   float collar = max(min(max(w.x, w.y), 0.0) + length(max(w, 0.0)) - edge, 0.5 * hexagon - p.z);
   body = min(body, collar);
   // the ring is a little narrower than the thread and lies just below the rim of the collar
   float bore = max(metricBore(p, size, hexagon, threaded != 0, clearance), p.z - hexagon);
   // its opening starts in the chamfer above the thread, so the two bores join without cutting the thread
   float ring_bottom = hexagon - metricBoreMargin(hexagon, metricPitch(size));
   bore = min(bore, max(r - 0.94 * major, ring_bottom - p.z));
   bore = min(bore, max(r - lip, 0.92 * height - p.z));
   return max(body, -bore);
}
