// @node escape_wheel
// @name Escape Wheel
// @category Turning
// @tags clock, watch, escapement, ratchet, tick
// @order 2460
// @create radius(radius)
// @param teeth float count 15 min=8 max=60 label="Teeth"
// @param radius float length 20 min=0.5 label="Radius (tips)"
// @param thickness float length 2 min=0.05 label="Thickness"
// @param bore_diameter float length 3 min=0 label="Bore diameter"
// @param spokes float count 4 min=0 max=8 label="Spokes"
// @param clockwise float count 0 choices="Counterclockwise|Clockwise" label="Runs"
// The last wheel of a clock's train. Set an Escape Anchor to it with Turned by: it then runs in ticks, half a tooth at a
// time, and so does the whole train. Runs follows from the train by itself.

// a tooth as a corner list in the plane of the wheel, its tip on the X axis; lengths in tip radii
float escape_wheel_tooth(vec2 p, float pitch)
{
   float root = 0.94 * (1.0 - 0.38 * pitch);
   vec2 corners[4] = vec2[4](
      vec2(cos(0.06 * pitch), -sin(0.06 * pitch)), vec2(1.0, 0.0),
      root * vec2(cos(0.12 * pitch), -sin(0.12 * pitch)), root * vec2(cos(0.62 * pitch), -sin(0.62 * pitch)));
   float d = 1e9;
   float inside = 1.0;
   for (int i = 0; i < 4; i++)
   {
      vec2 from = corners[i];
      vec2 side = corners[(i + 1) % 4] - from;
      vec2 q = p - from;
      vec2 away = q - side * clamp(dot(q, side) / dot(side, side), 0.0, 1.0);
      d = min(d, dot(away, away));
      inside = min(inside, side.x * q.y - side.y * q.x);
   }
   return (inside > 0.0) ? -sqrt(d) : sqrt(d);
}

float sdf(vec3 p)
{
   // axis Z, standing on z = 0
   float n = max(floor(teeth + 0.5), 3.0);
   float pitch = 6.28318530718 / n;
   vec2 q = p.xy / radius;
   q.y = (clockwise > 0.5) ? -q.y : q.y;
   float r = length(q);

   // the tooth whose middle is nearest, and the next one on the other side of the point
   float a = atan(q.y, q.x) + 0.31 * pitch;
   float index = floor(a / pitch + 0.5);
   float other = index + ((a > index * pitch) ? 1.0 : -1.0);
   float d = r - (1.0 - 0.38 * pitch);
   for (int i = 0; i < 2; i++)
   {
      float turn = ((i == 0) ? index : other) * pitch;
      d = min(d, escape_wheel_tooth(vec2(cos(turn) * q.x + sin(turn) * q.y, cos(turn) * q.y - sin(turn) * q.x), pitch));
   }
   d *= radius;
   r *= radius;

   float count = floor(spokes + 0.5);
   if (count > 0.5)
   {
      // windows between the hub, the rim and the spokes
      float rim = radius * max(0.9 * (1.0 - 0.38 * pitch) - 0.06, 0.3);
      float hub = max(0.5 * bore_diameter + 0.05 * radius, 0.16 * radius);
      float sector = 6.28318530718 / count;
      float turn = abs(mod(atan(q.y, q.x) + 0.5 * sector, sector) - 0.5 * sector);
      float spoke = r * sin(min(turn, 1.5707963)) - 0.035 * radius;
      float window = max(max(r - rim, hub - r), -spoke);
      d = max(d, -window);
   }
   d = max(d, 0.5 * bore_diameter - r);
   vec2 w = vec2(d, abs(p.z - 0.5 * thickness) - 0.5 * thickness);
   return min(max(w.x, w.y), 0.0) + length(max(w, 0.0));
}
