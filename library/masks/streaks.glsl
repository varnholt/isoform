// @node streaks
// @name Streaks
// @category Masks
// @order 65
// @param amount float scalar 0.5 min=0 max=1
// @param size float length 40 min=0.05 label="Longest"
// @param unevenness float scalar 0.6 min=0 max=1
// @param seed float scalar 1 min=0 max=100 step=1
// @param width float length 2.5 min=0.05 label="Width"
float mask(SurfaceInfo info)
{
   // what rain washed down steep faces: each streak starts sharply and fades on its way down. Down is the scene's -Z.
   float steep = 1.0 - smoothstep(0.7, 0.92, abs(info.normal.z));
   if (steep <= 0.0)
   {
      return 0.0;
   }
   float cover = 0.0;
   for (int i = SURFACE_LOOP_ZERO; i < 2; i++)
   {
      // two sets of streaks that start half a length apart
      float shift = 0.5 * float(i);
      float level = (floor(info.position.z / size + shift) + 1.0 - shift) * size;
      float fallen = (level - info.position.z) / size;
      vec3 source = wearSource(info.position, info.normal, level);
      vec3 q = wearPoint(vec3(source.xy, 0.37 * level), width, seed + 3.0 * float(i));
      q.xy += 0.5 * unevenness * (noise(vec3(info.position.z / (5.0 * width), q.x * 0.3, q.y * 0.3)) - 0.5);
      float line = 0.65 * noise(q) + 0.35 * noise(2.7 * q);
      float start = 0.4 * unevenness * noise(0.6 * q + 11.0);
      float run = mix(1.0, 0.25 + 0.75 * noise(0.8 * q + 23.0), unevenness) * (1.0 - start);
      float fade = smoothstep(start, start + 0.03, fallen) * (1.0 - smoothstep(start + 0.1 * run, start + run, fallen));
      float needed = mix(0.85, 0.15, amount);
      cover = max(cover, smoothstep(needed, needed + 0.3, line) * fade);
   }
   return cover * steep * step(0.001, amount);
}
