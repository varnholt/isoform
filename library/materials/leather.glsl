// @node leather
// @name Leather
// @category Materials
// @order 42
// @param color vec3 color 0.08 0.036 0.018 min=0 max=1 label="Colour"
// @param grain float scalar 0.6 min=0 max=1 label="Grain strength"
// @param roughness float scalar 0.62 min=0 max=1
Look material(SurfaceInfo info)
{
   // pebbled grain crossed by fine creases; creases sit lower, darker and rougher
   vec3 q = info.local / 2.5;
   float pebble = fbm(q * vec3(2.2, 2.2, 2.2));
   float crease = 1.0 - abs(fbm(q * vec3(4.2, 4.2, 1.5)) * 2.0 - 1.0);
   float ridge = smoothstep(0.3, 0.8, pebble * 0.72 + crease * 0.28);
   float fine = noise(q * 10.0);
   vec3 c = color * (0.66 + 0.52 * ridge) * (0.92 + 0.16 * fine);
   float r = clamp(roughness + grain * 0.18 * (1.0 - ridge), 0.05, 1.0);
   return Look(c, r, 0.0, vec3(0.0), 0.0);
}
