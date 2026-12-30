// @node thin_shell
// @name Thin Shell
// @category Materials
// @order 18
// @param color vec3 color 0.95 0.72 0.48 min=0 max=1 label="Colour"
// @param glow float scalar 0.5 min=0 max=1 label="Lets light through"
// @param roughness float scalar 0.6 min=0.55 max=1
// Seashell, porcelain, paper or a leaf: matte, and thin enough for a light behind it to glow through. The glow shows in
// path traced pictures.
Look material(SurfaceInfo info)
{
   return Look(color, roughness, 0.0, vec3(0.0), glow);
}
