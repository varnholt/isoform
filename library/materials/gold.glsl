// @node gold
// @name Gold
// @category Materials
// @order 21
// @param color vec3 color 1.0 0.56 0.12 min=0 max=1 label="Gold colour"
// @param roughness float scalar 0.09 min=0 max=1
// @param wear float scalar 0.25 min=0 max=1 label="Surface wear"
Look material(SurfaceInfo info)
{
   // polished gold with fine scratches that soften the reflections a little
   vec3 q = info.local * 1.8;
   float fine = noise(q * vec3(16.0, 1.2, 12.0));
   float broad = noise(q * vec3(1.1, 9.0, 14.0));
   float scratches = fine * 0.55 + broad * 0.45;
   float r = clamp(roughness + wear * 0.2 * (scratches - 0.5), 0.02, 1.0);
   return Look(color * (0.96 + 0.08 * scratches), r, 1.0, vec3(0.0), 0.0);
}
