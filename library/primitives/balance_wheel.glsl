// @node balance_wheel
// @name Balance Wheel
// @category Mechanical
// @order 1061
// @create radius(radius)
// @param radius float length 44 min=5 label="Radius"
// @param rim float length 4 min=0.2 label="Rim width"
// @param thickness float length 5 min=0.2 label="Thickness"
// @param arms float count 3 min=2 max=6 label="Arms"
// @param screws float count 16 min=0 max=40 label="Rim screws"
// @param screw_size float length 2.2 min=0.1 label="Screw radius"
// The swinging wheel of a watch: a smooth rim on slim arms, with little weight screws around it. The Part mask gives each
// part its own material: 1 wheel, 2 screws. Stands on z = 0.
float sdf(vec3 p)
{
   p.z -= 0.5 * thickness;
   float r = length(p.xy);
   float angle = atan(p.y, p.x);
   vec2 q = abs(vec2(r - radius + 0.5 * rim, p.z)) - 0.5 * vec2(rim, thickness);
   float ring = min(max(q.x, q.y), 0.0) + length(max(q, 0.0));
   ring = max(ring, 0.7071 * (q.x + q.y + 0.18 * rim));

   float sector = 6.28318530718 / max(floor(arms + 0.5), 1.0);
   float a = angle - sector * floor(angle / sector + 0.5);
   float across = abs(r * sin(a)) - 0.55 * rim * mix(1.5, 1.0, clamp(r / radius, 0.0, 1.0));
   vec3 b = vec3(max(across, -r * cos(a)), abs(p.z) - 0.28 * thickness, r - radius + 0.5 * rim);
   float arm = max(b.x, max(b.y, b.z));
   float hub = max(r - 1.6 * rim, abs(p.z) - 0.4 * thickness);
   arm = min(arm, hub);
   float k = 0.5 * rim;
   float h = max(k - abs(ring - arm), 0.0) / k;
   float d = min(ring, arm) - 0.25 * k * h * h;
   surface_part = 1.0;

   if (screws > 0.5)
   {
      // each screw's axis points outwards; its head sits just off the rim, on a thinner neck
      float step_angle = 6.28318530718 / floor(screws + 0.5);
      float s = angle - step_angle * (floor(angle / step_angle) + 0.5);
      vec2 side = vec2(r * sin(s), p.z);
      float out_mm = r * cos(s) - radius;
      float neck = max(length(side) - 0.5 * screw_size, abs(out_mm) - 0.8 * screw_size);
      vec2 e = vec2(length(side) - screw_size, abs(out_mm - 1.4 * screw_size) - 0.9 * screw_size);
      float head = max(max(e.x, e.y), 0.7071 * (e.x + e.y + 0.3 * screw_size));
      head = max(head, -max(abs(side.x) - 0.17 * screw_size, 1.8 * screw_size - out_mm));
      float screw = min(neck, head);
      surface_part = (screw < d) ? 2.0 : 1.0;
      d = min(d, screw);
   }
   return 0.9 * d;
}
