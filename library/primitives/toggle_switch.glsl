// @node toggle_switch
// @name Toggle Switch
// @category Controls
// @tags lever, on off, bat, flip, cockpit, power, panel, SPDT
// @order 2630
// @param size float length 6 min=2 max=40 label="Panel hole"
// @param tilt float angle 14 min=-25 max=25 label="Lever angle"
// @param panel float length 2 min=0 max=10 label="Panel thickness"
// @param lever_length float length 0 min=0 max=300 zero=standard label="Lever length"
// @param lever_width float length 0 min=0 max=300 zero=standard label="Lever width"
// @param thread_height float length 0 min=0 max=300 zero=standard label="Thread height"
// @param body_width float length 0 min=0 max=300 zero=standard label="Body width"
// @param body_length float length 0 min=0 max=300 zero=standard label="Body length"
// @param body_depth float length 0 min=0 max=300 zero=standard label="Body depth"
float sdf(vec3 p)
{
   // the panel's front is z = 0: the nut lies on it, the box is behind. The lever tips along the y axis
   float hole = 0.5 * size;
   float top = metricOwn(thread_height, 1.45 * hole, 0.85 * hole, 10.0 * hole);
   float edge = 0.08 * hole;
   float back = -panel;
   vec2 q = vec2(length(p.xy), p.z);
   vec3 half_box = 0.5 * vec3(metricOwn(body_width, 2.7 * hole, 2.1 * hole, 40.0 * hole),
                              metricOwn(body_length, 4.3 * hole, 2.1 * hole, 40.0 * hole),
                              metricOwn(body_depth, 3.2 * hole, 1.1 * hole, 40.0 * hole));
   float tags = min(1.35 * hole, half_box.y - 0.3 * hole);  // distance between the solder tags
   float level = abs(p.z - back + half_box.z) - half_box.z;
   float box = machineRectangle(p.xy, vec2(half_box.x, half_box.y), 0.15 * hole);
   float d = metricIntersect(box, level);
   float neck = metricIntersect(q.x - 0.96 * hole, max(p.z - top, back - hole - p.z));
   neck = max(neck, 0.7071068 * (q.x - 0.96 * hole + p.z - top + 2.0 * edge));
   d = min(d, neck);
   float nut_height = 0.62 * hole;
   float flats = 2.67 * hole;
   float flat_level = abs(p.z - 0.5 * nut_height) - 0.5 * nut_height;
   float nut = metricIntersect(metricHexagon(p.xy, flats), flat_level);
   nut = max(max(nut, 0.5 * (q.x - 0.475 * flats) + 0.8660254 * flat_level), hole - q.x);
   d = min(d, nut);
   // three solder tags
   vec3 t = vec3(p.x, abs(p.y), p.z - back + 2.0 * half_box.z);
   t.y = min(t.y, abs(t.y - tags));
   vec3 tag = abs(vec3(t.x, t.y, t.z + 0.5 * hole)) - vec3(0.4 * hole, 0.12 * hole, 0.8 * hole);
   d = min(d, min(max(tag.x, max(tag.y, tag.z)), 0.0) + length(max(tag, 0.0)));
   float angle = tilt;
   float small = 0.34 * hole;
   float large = 0.5 * metricOwn(lever_width, 1.04 * hole, 0.3 * hole, 1.6 * hole);
   float least = large + 0.7 * hole + 3.0 * max(large - small, 0.0);
   float lever = metricOwn(lever_length, 3.62 * hole, least, 40.0 * hole) + 0.5 * hole - large;
   vec3 l = vec3(p.x, p.y * cos(angle) + (p.z - top + 0.5 * hole) * sin(angle), (p.z - top + 0.5 * hole) * cos(angle) - p.y * sin(angle));
   return min(d, max(machineRoundCone(l, small, large, lever), top - 0.5 * hole - p.z));
}
