// @node vent_plate
// @name Vent Plate
// @category Panels
// @tags grille, louvre, air vent, slots, cover, cooling, case
// @order 2910
// @param width float length 80 min=4 max=1000 label="Width"
// @param depth float length 60 min=4 max=1000 label="Depth"
// @param thickness float length 2.5 min=0.2 max=50 label="Thickness"
// @param slots float count 6 min=1 max=40 label="Slots"
// @param slot_width float length 3.5 min=0.2 max=100 label="Slot width"
// @param border float length 11 min=1 max=200 label="Border"
// @param corner float length 5 min=0 max=100 label="Corner radius"
// @param size float count 2 choices=M2|M2.5|M3|M4|M5|M6|M8|M10|M12 label="Screw"
float sdf(vec3 p)
{
   // lies on z = 0; the slots run along x, a screw goes into every corner
   vec2 half_size = 0.5 * vec2(width, depth);
   float b = min(border, 0.6 * min(half_size.x, half_size.y));
   vec2 field = half_size - b;
   float hole = min(metricHoleRadius(size, 1.0), 0.3 * b);
   float count = floor(slots + 0.5);
   float pitch = 2.0 * field.y / count;
   float w = 0.5 * min(slot_width, min(0.7 * pitch, field.x));
   float end = field.x - min(0.5 * pitch - w, 0.3 * field.x) - w;
   vec2 q = vec2(p.x, p.y);
   float d = machineRectangle(q, half_size, clamp(corner, 0.05 * b, 0.5 * b));
   d = max(d, w - length(vec2(max(abs(q.x) - end, 0.0), machineRow(q.y, count, pitch))));
   d = max(d, hole - length(abs(q) - half_size + 0.5 * b));
   return metricIntersect(d, abs(p.z - 0.5 * thickness) - 0.5 * thickness);
}
