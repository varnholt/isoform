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
   // what rain washed down steep faces: each streak starts broad and fades on its way down. Down is the scene's -Z.
   float steep = 1.0 - smoothstep(0.5, 0.8, abs(info.normal.z));
   if (steep <= 0.0)
   {
      return 0.0;
   }
   float cover = 0.0;
   for (int i = SURFACE_LOOP_ZERO; i < 2; i++)
   {
      // two sets of streaks that start half a length apart
      float shift = 0.5 * float(i) + 0.17;
      float level = (floor(info.position.z / size + shift) + 1.0 - shift) * size;
      float fallen = (level - info.position.z) / size;
      vec3 source = wearSource(info.position, info.normal, level);
      vec3 q = wearPoint(vec3(source.xy, 0.37 * level), width, seed + 3.0 * float(i));
      q.xy += 0.4 * unevenness * (noise(vec3(info.position.z / (4.0 * width), q.x * 0.3, q.y * 0.3)) - 0.5);
      // where and how far each one runs varies much slower than the streaks are wide, but not in step with them
      float start = 0.6 * unevenness * noise(0.7 * q + 11.0);
      float run = mix(1.0, 0.15 + 0.85 * noise(0.9 * q + 23.0), unevenness) * (1.0 - start);
      float along = clamp((fallen - start) / run, 0.0, 1.0);
      float fade = smoothstep(0.0, 0.12, along) * (1.0 - along) * (1.0 - along);
      // broad where the water gathers, thinner further down; some places get far more of it than others
      float crowd = mix(0.5, noise(0.12 * q + 5.0), unevenness);
      float line = 0.6 * noise(q) + 0.4 * noise(2.9 * q) + 0.5 * (crowd - 0.5) - 0.12 * along;
      float needed = mix(0.95, 0.2, amount);
      cover = max(cover, smoothstep(needed, needed + 0.3, line) * fade);
   }
   return min(1.4 * cover, 1.0) * steep * step(0.001, amount);
}
