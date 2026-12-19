// @node chrome
// @name Chrome
// @category Materials
// @order 22
// @param color vec3 color 0.9 0.93 0.97 min=0 max=1 label="Chrome colour"
// @param roughness float scalar 0.05 min=0 max=1
// @param smudges float scalar 0.2 min=0 max=1 label="Smudges and wipe marks"
Look material(SurfaceInfo info)
{
   // near-mirror chrome with soft fingerprints and faint wipe marks in the roughness
   float smudge = max(fbm(info.local * 0.35) - 0.35, 0.0);
   float wipe = noise(info.local * vec3(2.0, 16.0, 2.0));
   float r = clamp(roughness + smudges * (0.22 * smudge + 0.06 * (wipe - 0.5)), 0.01, 1.0);
   return Look(color, r, 1.0, vec3(0.0), 0.0);
}
