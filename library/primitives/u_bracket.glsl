// @node u_bracket
// @name U Bracket
// @category Structure
// @tags channel, clevis, bent sheet, cradle, motor mount, mounting
// @order 2730
// @param base float length 50 min=8 max=600 label="Base"
// @param upright float length 30 min=5 max=400 label="Sides"
// @param width float length 25 min=3 max=600 label="Width"
// @param thickness float length 2 min=0.3 max=30 label="Thickness"
// @param columns float count 2 min=1 max=12 label="Holes along base"
// @param holes float count 1 min=1 max=8 label="Holes across"
// @param size float count 4 choices=M2|M2.5|M3|M4|M5|M6|M8|M10|M12 label="Screw"
float sdf(vec3 p)
{
   // a bent sheet: the base lies on z = 0 round the origin, both sides stand up
   float t = min(thickness, 0.12 * min(0.5 * base, upright));
   float half_width = 0.5 * width;
   float along = floor(columns + 0.5);
   float count = floor(holes + 0.5);
   float pitch = width / count;
   float base_pitch = (base - 4.0 * t) / along;
   float room = 0.5 * min(min(pitch, base_pitch), upright - 2.0 * t);
   float hole = min(metricHoleRadius(size, 1.0), 0.6 * room);
   vec3 q = vec3(0.5 * base - abs(p.x), p.y, p.z);
   float d = min(machineLeg(q, 2.0 * t, 1e4, half_width, 0.0, t), machineLeg(vec3(q.z, q.y, q.x), 2.0 * t, upright, half_width, 0.5 * room, t));
   d = min(d, machineBend(q, half_width, t));
   float y = machineRow(p.y, count, pitch);
   d = max(d, hole - length(vec2(machineRow(p.x, along, base_pitch), y)));
   return max(d, hole - length(vec2(p.z - 0.5 * upright - t, y)));
}
