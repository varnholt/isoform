// @node chain
// @name Chain
// @category Structure
// @tags links, iron, metal, hanging, swing, lamp, anchor, dungeon, drawbridge
// @order 2792
// @dress basic color=0.17,0.165,0.16 roughness=0.42 metallic=0.85
// @param links float count 11 min=1 max=300 label="Links"
// @param span float length 14 min=0.5 max=2000 label="Link length"
// @param width float length 9 min=0.4 max=2000 label="Link width"
// @param wire float length 2.4 min=0.05 max=500 label="Wire diameter"
// @param curve float angle 100 min=0 max=330 label="Hang"
float sdf(vec3 p)
{
   // along x through the origin, which is the lowest point when it hangs; every second link is turned by a quarter
   float count = floor(links + 0.5);
   float d0 = min(wire, min(0.29 * width, 0.2 * span));
   float bend = 0.5 * (width - d0);
   float straight = max(0.5 * (span - width), 0.0);
   float pitch = 2.0 * (straight + bend) - 1.02 * d0;
   float step_angle = curve / count;
   bool hangs = step_angle > 1e-3;
   float ring = hangs ? 0.5 * pitch / sin(0.5 * step_angle) : 0.0;
   float place = hangs ? atan(p.x, ring - p.z) / step_angle : p.x / pitch;
   float nearest = floor(place + 0.5 * count);
   float d = 1e6;
   for (int k = -1; k < 2; ++k)
   {
      float i = clamp(nearest + float(k), 0.0, count - 1.0);
      float at = i - 0.5 * (count - 1.0);
      vec3 q = vec3(p.x - pitch * at, p.y, p.z);
      if (hangs)
      {
         float a = step_angle * at;
         vec2 e = vec2(p.x, p.z - ring);
         q = vec3(e.x * cos(a) + e.y * sin(a), p.y, e.y * cos(a) - e.x * sin(a) + ring);
      }
      if (mod(i, 2.0) > 0.5) q = vec3(q.x, q.z, -q.y);
      float x = max(abs(q.x) - straight, 0.0);
      d = min(d, length(vec2(length(vec2(x, q.y)) - bend, q.z)) - 0.5 * d0);
   }
   return d;
}
