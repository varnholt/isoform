// @node toggle_switch
// @name Toggle Switch
// @category Controls
// @tags lever, on off, bat, flip, cockpit, power, panel, SPDT
// @order 2630
// @param size float length 6 min=2 max=40 label="Panel hole"
// @param tilt float angle 14 min=-25 max=25 label="Lever"
// @param panel float length 2 min=0 max=10 label="Panel thickness"
float sdf(vec3 p)
{
   // the panel's front is z = 0: the nut lies on it, the box is behind. The lever tips along the y axis
   float hole = 0.5 * size;
   float top = 1.45 * hole;
   float edge = 0.08 * hole;
   float back = -panel;
   vec2 q = vec2(length(p.xy), p.z);
   vec3 half_box = vec3(1.35 * hole, 2.15 * hole, 1.6 * hole);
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
   t.y = min(t.y, abs(t.y - 1.35 * hole));
   vec3 tag = abs(vec3(t.x, t.y, t.z + 0.5 * hole)) - vec3(0.4 * hole, 0.12 * hole, 0.8 * hole);
   d = min(d, min(max(tag.x, max(tag.y, tag.z)), 0.0) + length(max(tag, 0.0)));
   float angle = radians(tilt);
   vec3 l = vec3(p.x, p.y * cos(angle) + (p.z - top + 0.5 * hole) * sin(angle), (p.z - top + 0.5 * hole) * cos(angle) - p.y * sin(angle));
   return min(d, max(machineRoundCone(l, 0.34 * hole, 0.52 * hole, 3.6 * hole), top - 0.5 * hole - p.z));
}
