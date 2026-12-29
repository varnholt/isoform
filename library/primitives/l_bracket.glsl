// @node l_bracket
// @name L Bracket
// @category Structure
// @tags angle bracket, corner brace, bent sheet, shelf, mounting, 90 degrees
// @order 2720
// @param base float length 30 min=5 max=400 label="Base"
// @param upright float length 30 min=5 max=400 label="Upright"
// @param width float length 20 min=3 max=400 label="Width"
// @param thickness float length 2 min=0.3 max=30 label="Thickness"
// @param holes float count 1 min=1 max=8 label="Holes across"
// @param size float count 4 choices=M2|M2.5|M3|M4|M5|M6|M8|M10|M12 label="Screw"
float sdf(vec3 p)
{
   // a bent sheet: the base lies on z = 0 and runs along x, the upright stands on x = 0
   float t = min(thickness, 0.12 * min(base, upright));
   float half_width = 0.5 * width;
   float count = floor(holes + 0.5);
   float pitch = width / count;
   float room = 0.5 * min(pitch, min(base, upright) - 2.0 * t);
   float hole = min(metricHoleRadius(size, 1.0), 0.6 * room);
   float corner = 0.5 * room;
   vec3 q = vec3(p.z, p.y, p.x);
   float d = min(machineLeg(p, 2.0 * t, base, half_width, corner, t), machineLeg(q, 2.0 * t, upright, half_width, corner, t));
   d = min(d, machineBend(p, half_width, t));
   float y = machineRow(p.y, count, pitch);
   d = max(d, hole - length(vec2(p.x - 0.5 * base - t, y)));
   return max(d, hole - length(vec2(p.z - 0.5 * upright - t, y)));
}
