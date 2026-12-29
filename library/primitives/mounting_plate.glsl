// @node mounting_plate
// @name Mounting Plate
// @category Structure
// @tags drilled plate, base plate, adapter, mending plate, cover, holes, flange
// @order 2710
// @param plate_length float length 60 min=4 max=600 label="Length"
// @param width float length 40 min=4 max=600 label="Width"
// @param thickness float length 3 min=0.3 max=50 label="Thickness"
// @param corner float length 5 min=0 max=100 label="Corner radius"
// @param columns float count 2 min=1 max=12 label="Holes along"
// @param rows float count 2 min=1 max=12 label="Holes across"
// @param margin float length 8 min=1 max=200 label="Holes from edge"
// @param size float count 4 choices=M2|M2.5|M3|M4|M5|M6|M8|M10|M12 label="Screw"
// @param countersunk float count 0 choices=Straight|Countersunk label="Holes"
float sdf(vec3 p)
{
   // lies on z = 0; the holes let the screw through (ISO 273), a countersunk one takes its head flush with the top
   vec2 half_size = 0.5 * vec2(plate_length, width);
   vec2 count = floor(vec2(columns, rows) + 0.5);
   float edge = min(margin, 0.4 * min(plate_length, width));
   vec2 pitch = 2.0 * (half_size - edge) / max(count - 1.0, 1.0);
   float room = min(edge, 0.5 * min(count.x > 1.5 ? pitch.x : plate_length, count.y > 1.5 ? pitch.y : width));
   float hole = min(metricHoleRadius(size, 1.0), 0.45 * room);
   float head = min(min(metricDiameter(size), 0.75 * room), hole + 0.8 * thickness);
   float round_corner = min(corner, min(0.9 * edge, 2.0 * (edge - (countersunk > 0.5 ? head : hole))));
   vec2 q = vec2(machineRow(p.x, count.x, pitch.x), machineRow(p.y, count.y, pitch.y));
   float level = abs(p.z - 0.5 * thickness) - 0.5 * thickness;
   float d = metricIntersect(machineRectangle(vec2(p.x, p.y), half_size, round_corner), level);
   d = max(d, hole - length(q));
   if (countersunk > 0.5) d = max(d, 0.7071068 * (head - length(q) - max(thickness - p.z, 0.0)));
   return d;
}
